// jsp_ghost_gt.h -- ENHANCEMENT (offline only, off until the player turns it on): Ghost Training GT0, the pure part. No game or runtime
// calls, so installer/tools/ghost_gt_test.cpp runs it on the host. The glue is feat_ghost_training.cpp (the Training menu's Ghost category,
// the COM-row Ghost of Training's Character Select, the match rules); the ghost itself is jsp_ghost.cpp / jsp_ghost_core.h (Phase 1).
//
// What is here:
//   - the offline gate: every ghost row is refused in a rollback run, an online session, the online lobby or the online battle mode;
//   - the match rules: a ghost fight is ALWAYS a standard match (the owner 2026-11-29: "when you turn ghost mode on you have to play it like
//     a standard match, there wont be a lab rules option"): real KOs, the game's 300 s timer, normal health and gauges, no refill, nothing
//     infinite, no dummy. The Training effects are saved when a ghost fight begins and put back as they were when ghost mode is left;
//   - the ghost list (installed .jghost files, the opponent's character only);
//   - "What would they do here?": the ghost table's top 3 replies for the situation now, with shares and how sure the table is (the same
//     key and back-off ladder the policy uses, jsp_ghost_core.h Policy::lookup);
//   - the consent step of "Record my fights" (off by default; the text first, a second press agrees);
//   - the tester summary of a ghost fight (decisions, own table / house / CPU fallback shares, punished).
// Every word is ASCII (the game's system font SpFt draws it: jsp_train_skin.h).
#pragma once
#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "jsp_ghost_core.h"

namespace jgt {

// ---- the offline gate ---------------------------------------------------------------------------------------------------------------------
struct Gate {
    bool session = false;      // jsp_session_on(): a rollback run, a running session or a re-run tick
    bool lobby = false;        // jsp_net_lobby_phase() != 0: the online lobby or a rollback match
    bool online_mode = false;  // the battle mode object is the online one (Friendly / Rank Match)
    bool native_online = false;// jsp_native_fight_online(): a native online fight
};
inline bool offline(const Gate& g) { return !g.session && !g.lobby && !g.online_mode && !g.native_online; }
inline const char* refusal(const Gate& g)
{
    return g.session ? "Offline only: a rollback session is on" : g.lobby ? "Offline only: online lobby" : g.online_mode ? "Offline only: online battle"
         : g.native_online ? "Offline only: online fight" : "";
}

// ---- levels ---------------------------------------------------------------------------------------------------------------------------------
inline const char* level_name(int l) { return l == 1 ? "Easy" : l == 2 ? "Normal" : l == 3 ? "Hard" : "Full"; }
inline int level_step(int l, int dir) { l += dir < 0 ? -1 : 1; return l < 1 ? 4 : l > 4 ? 1 : l; }
inline const char* level_help(int l)
{
    return l == 1 ? "Easy: slower, makes mistakes." : l == 2 ? "Normal: plays like the player." : l == 3 ? "Hard: faster and sharper." : "Full: the player at their best.";
}
inline constexpr int kDefaultLevel = 2;   // Normal (the UX review C11: never Full by default)
// When the ghost has no answer: first the house ghost of that fighter (Design B), then the game's own CPU (jsp_ghost_core.h Policy,
// kCpuStay) at stars that match the level, never a 5-star CPU behind an Easy ghost.
inline int fallback_stars(int level) { return level <= 1 ? 2 : level == 2 ? 3 : level == 3 ? 4 : 5; }

// ---- the match rules ---------------------------------------------------------------------------------------------------------------------
// What a fight's rules are. Training: no KO (damage stops at 1 health), refill, unlimited time, position resets, readout. A ghost fight:
// the standard match.
struct MatchRules { bool no_ko, refill, time_unlimited, resets, readout; int time_s; };
inline constexpr int kStandardTime = 300;   // the game's own default time limit (Stage Select's choice 1 = 300 s; TRAINING_MODE.md)
inline MatchRules rules_for(bool ghost_fight)
{
    if (ghost_fight) return MatchRules{ false, false, false, false, false, kStandardTime };
    return MatchRules{ true, true, true, true, true, 0 };
}
// The Training settings a ghost fight turns off. Values as the Training menu shows them (feat_training_menu.cpp value_of).
struct TrainState {
    int stamina = 0;       // Unlimited Stamina (jsp_tr_flag 0)
    int freecam = 0;       // Free Camera (jsp_tr_flag 1): the fighters stand still while it is on
    int nocool = 0;        // Support cooldown off (train_opt_value 2)
    int burst = 0;         // Infinite Victory Burst (train_opt_value 3)
    int stars = 0;         // CPU Level (train_opt_value 0): 0 = the training dummy
    int behavior = 0;      // CPU Behavior (train_opt_value 1)
    bool operator==(const TrainState& o) const { return stamina == o.stamina && freecam == o.freecam && nocool == o.nocool && burst == o.burst && stars == o.stars && behavior == o.behavior; }
};
// The standard-match state for a ghost fight at this level: nothing infinite, no cooldown switch, no free camera, the CPU fights (never a
// dummy) at the fallback stars; the behaviour row is left as it was (it means nothing for a fighting CPU).
inline TrainState standard_state(const TrainState& now, int level)
{
    TrainState m = now;
    m.stamina = 0; m.freecam = 0; m.nocool = 0; m.burst = 0; m.stars = fallback_stars(level);
    return m;
}
// Save on entry, put back on leave. enter() twice keeps the first saving (a level change in a ghost fight does not lose the player's own).
class Rules {
public:
    bool active() const { return on_; }
    TrainState enter(const TrainState& now, int level) { if (!on_) { saved_ = now; on_ = true; } return standard_state(now, level); }
    // GT1: a "Practice this" drill: the player's own practice settings, but the CPU slot fights (the ghost rides its AI driver)
    TrainState enter_drill(const TrainState& now, int level) { if (!on_) { saved_ = now; on_ = true; } TrainState m = saved_; m.stars = fallback_stars(level); return m; }
    TrainState leave() { on_ = false; return saved_; }
    const TrainState& saved() const { return saved_; }
private:
    bool on_ = false;
    TrainState saved_;
};

// ---- GT1: the live fight timer (run g8: the battle settings said 300 but the HUD showed TIME infinity: the game's Restart keeps the
// fight's own timer). The fight's time rule is an object of class 0x00879730 (made by the battle world's rule factory 0x0003018C,
// constructor 0x00101564; its update 0x001015E4 is vtable slot 0x10). func_00101434 sets it up from the world's time limit (world + 8)
// through func_00100E98: R+0x14 / R+0x18 the limit in ticks, R+0x1C the limit in seconds, R+0x28 1 = unlimited. The update
// func_00100F80 compares the counter at R+0x2C (+0 / +4, one a tick) with R+0x18; when it is reached it writes time up into the round
// result (M+0 = 4, M+4 = 2) and ends the round; every tick it sends the HUD timer the seconds left and the unlimited flag, so the HUD
// follows the flag. Ticks a second: *(0x0094B790 + 4) (func_00717C9C; 60 expected). ASSUMPTION: static analysis of the US 1.00 code.
inline constexpr uint32_t kRuleVt = 0x00879730u, kRuleUpdate = 0x001015E4u;
struct RuleTime { uint32_t t0 = 0, t1 = 0, secs = 0, unlimited = 1, c0 = 0, c1 = 0; };   // R+0x14, +0x18, +0x1C, +0x28, +0x2C, +0x30
struct TimerWrite { bool write = false; RuleTime v; const char* why = ""; };
class TimerFix {
public:
    // want: the seconds this fight must run (0 = Training's unlimited); rate: the game's ticks a second; rule: the rule object (its address,
    // only to see a new fight's object); r: its fields now. Returns what to write (write false: nothing).
    TimerWrite step(int want, uint32_t rate, uint32_t rule, const RuleTime& r)
    {
        TimerWrite w; w.v = r;
        if (rule != rule_) { rule_ = rule; ours_ = false; last_c1_ = r.c1; }
        if (rate < 1 || rate > 240) rate = 60;
        const bool back = r.c1 + rate < last_c1_;   // the counter went back by more than a second: the game restarted the round
        last_c1_ = r.c1;
        if (want > 0) {
            const bool need = r.unlimited != 0 || (ours_ && (back || r.secs != (uint32_t)want));
            if (!need) return w;
            w.v.unlimited = 0; w.v.secs = (uint32_t)want;
            w.v.t1 = r.c1 + rate * (uint32_t)want; w.v.t0 = r.c0 + rate * (uint32_t)want;
            w.write = true; w.why = r.unlimited ? "the fight had no time limit" : back ? "the round restarted" : "another limit";
            ours_ = true;
            return w;
        }
        if (ours_ && r.unlimited == 0) {   // practice again: the fight's own Unlimited back (as func_00100E98 sets it for 0)
            w.v.unlimited = 1; w.v.t0 = w.v.t1 = w.v.secs = 0;
            w.write = true; w.why = "practice rules: unlimited again";
        }
        ours_ = false;
        return w;
    }
    bool ours() const { return ours_; }
    void forget() { rule_ = 0; ours_ = false; last_c1_ = 0; }
private:
    uint32_t rule_ = 0, last_c1_ = 0;
    bool ours_ = false;
};

inline std::vector<std::string> style_tags(const jgh::Ghost& g);   // below (GT1)
// ---- the ghost list --------------------------------------------------------------------------------------------------------------------
struct Entry { std::string path, alias; int character = -1, level = 4; uint32_t matches = 0; bool house = false; std::vector<std::string> tags; };
// From a file's bytes: a valid ghost of this game (jgh::load, the whole file checked) of the character `ch` (< 0: any). false + why.
inline bool entry_of(const std::string& path, const uint8_t* d, size_t n, int ch, Entry* e, std::string* why)
{
    jgh::Ghost g;
    if (!jgh::load(d, n, &g, why, jgh::kGameplayId, ch)) return false;
    e->path = path; e->alias = g.alias; e->character = g.character; e->level = g.level; e->matches = g.matches; e->house = (g.flags & 1) != 0;
    e->tags = style_tags(g);
    return true;
}
// sorted: player ghosts first, then by alias, then path (a stable order for the menu)
inline void sort_entries(std::vector<Entry>* v)
{
    std::sort(v->begin(), v->end(), [](const Entry& a, const Entry& b) {
        if (a.house != b.house) return !a.house;
        if (a.alias != b.alias) return a.alias < b.alias;
        return a.path < b.path; });
}
inline bool is_ghost_name(const std::string& n)
{
    if (n.size() < 8) return false;
    std::string t = n.substr(n.size() - 7);
    for (char& c : t) if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return t == ".jghost";
}

// ---- "What would they do here?" ---------------------------------------------------------------------------------------------------------
// GT1 (g8: three different actions all read "Wait"): the reply also keeps what the action does: its presses, its length (ticks, 30 a
// second) and the modifier held with its presses (R1 / L1 / L2 / R2, the default layout's keys).
struct Reply { int action = -1; int cls = jgh::kU; uint8_t dir = 0; uint16_t count = 0; double share = 0;
               int presses = 0; int ticks = 0; uint16_t mod = 0; bool attack_btn = false; };
struct Think {
    bool ok = false;             // a trusted entry was found (else the game's own CPU would answer)
    bool house = false;          // ... in the house ghost
    int level = -1;              // the ladder step: 0 exact .. 3 coarse
    uint32_t total = 0;          // samples behind the entry
    uint64_t key = 0;
    uint8_t f[jgh::kFeats] = {};
    int n = 0; Reply r[3];
};
// the ladder of jsp_ghost_core.h Policy::lookup (the first trusted level)
inline const jgh::KeyEnt* ladder(const jgh::Ghost& g, const uint8_t f[jgh::kFeats], int* level, uint64_t* key)
{
    for (int lv = 0; lv < 4; lv++) {
        const uint64_t k = jgh::make_key(lv, f);
        const jgh::KeyEnt* e = g.find(lv, k);
        if (e && e->total >= g.band.min_count[lv]) { *level = lv; *key = k; return e; }
    }
    return nullptr;
}
// the dominant stick direction of an action (the step held longest; 0 none)
inline uint8_t main_dir(const jgh::Action& a)
{
    int best = 0; uint8_t d = 0;
    for (int i = 0; i < a.steps && i < jgh::kMaxSteps; i++) if (a.s[i].dir && a.s[i].ticks > best) { best = a.s[i].ticks; d = a.s[i].dir; }
    return d;
}
// GT1: what an action does, for the reply words: press edges of the attack buttons (Square Triangle Circle Cross), its length, the
// modifier held with them (R1 0x0800, L1 0x0400, L2 0x0100, R2 0x0200)
inline constexpr uint16_t kAttackBtns = 0x8000u | 0x1000u | 0x2000u | 0x4000u, kModBtns = 0x0800u | 0x0400u | 0x0100u | 0x0200u;
inline void describe(const jgh::Action& a, Reply* r)
{
    uint16_t prev = 0; int presses = 0, ticks = 0; uint16_t mod = 0; bool atk = false;
    for (int i = 0; i < a.steps && i < jgh::kMaxSteps; i++) {
        const uint16_t b = a.s[i].buttons;
        if ((b & kAttackBtns) & ~(prev & kAttackBtns)) presses++;
        if (b & kAttackBtns) { atk = true; if (!mod) mod = b & kModBtns; }
        prev = b; ticks += a.s[i].ticks;
    }
    r->presses = presses; r->ticks = a.ticks ? a.ticks : ticks; r->mod = mod; r->attack_btn = atk;
}
// me = the ghost's fighter, opp = the player now, vg = the ghost's team gauge (-1 unknown), prev = the class of its last chunk (kU none).
// No reaction delay: the situation as it stands while paused (opp_then = opp).
inline Think what_would(const jgh::Ghost& g, const jgh::Ghost* house, const jgh::Obs& me, const jgh::Obs& opp, int32_t vg, int prev)
{
    Think t;
    jgh::features(g, me, opp, opp, vg, prev, t.f);
    const jgh::Ghost* src = &g;
    const jgh::KeyEnt* e = ladder(g, t.f, &t.level, &t.key);
    if (!e && house && house->character == g.character) {
        uint8_t fh[jgh::kFeats]; jgh::features(*house, me, opp, opp, vg, prev, fh);
        e = ladder(*house, fh, &t.level, &t.key);
        if (e) { src = house; t.house = true; }
    }
    if (!e) return t;
    t.ok = true;
    std::vector<Reply> all;
    uint32_t sum = 0;
    for (unsigned j = 0; j < e->n; j++) {
        const jgh::Choice& c = src->choi[e->first + j];
        Reply r; r.action = c.action; r.count = c.count; r.cls = src->act[c.action].cls; r.dir = main_dir(src->act[c.action]);
        describe(src->act[c.action], &r);
        all.push_back(r); sum += c.count;
    }
    t.total = e->total;
    std::stable_sort(all.begin(), all.end(), [](const Reply& a, const Reply& b) { return a.count > b.count; });
    for (size_t i = 0; i < all.size() && t.n < 3; i++) { all[i].share = sum ? double(all[i].count) / sum : 0; t.r[t.n++] = all[i]; }
    return t;
}
// A reply in plain words, from its class and its stick (relative to the line to the opponent: 1 toward, 5 away, 3 / 7 the sides)
// GT1: the move itself, not only its class (g8 showed "Wait" three times): a walk and its way, how long a wait or guard lasts, how many
// presses a string has, the modifier of a special, a jump with or without an attack. Short: the value column holds about 22 letters.
inline std::string secs_text(int ticks) { char b[16]; std::snprintf(b, sizeof b, "%.1fs", (ticks < 0 ? 0 : ticks) / 30.0); return b; }
inline const char* mod_name(uint16_t m) { return (m & 0x0800u) ? "R1" : (m & 0x0400u) ? "L1" : (m & 0x0200u) ? "R2" : (m & 0x0100u) ? "L2" : ""; }
inline std::string reply_words(const Reply& r)
{
    const bool in = r.dir == 1 || r.dir == 2 || r.dir == 8, out = r.dir >= 4 && r.dir <= 6, side = r.dir == 3 || r.dir == 7;
    const char* way = in ? " in" : out ? " back" : side ? " around" : "";
    const std::string n = r.presses > 1 ? " x" + std::to_string(r.presses) : std::string();
    switch (r.cls) {
    case jgh::kNeutral: return (r.dir ? std::string("Walk") + way : std::string("Wait")) + " " + secs_text(r.ticks);
    case jgh::kMove: return std::string(in ? "Dash in" : out ? "Back off" : side ? "Circle" : "Move") + " " + secs_text(r.ticks);
    case jgh::kLight: return "Light" + n + way;
    case jgh::kHeavy: return "Heavy" + n + way;
    case jgh::kSpecial: { const char* m = mod_name(r.mod); return std::string("Special") + (*m ? std::string(" ") + m : std::string()) + n + way; }
    case jgh::kAir: return std::string(r.attack_btn ? "Jump attack" : "Jump") + way;
    case jgh::kGuard: return "Guard " + secs_text(r.ticks);
    default: return "Something else";
    }
}
inline std::string pct(double share) { char b[16]; std::snprintf(b, sizeof b, "%d%%", int(share * 100.0 + 0.5)); return b; }
inline std::string reply_value(const Think& t, int i)
{
    if (!t.ok) return i == 0 ? "The CPU fills in" : "-";
    if (i >= t.n) return "-";
    return reply_words(t.r[i]) + " " + pct(t.r[i].share);
}
// how sure, in the player's words (never "L0..L3": "Level" is Easy..Full only). Exact situation = High, close = Medium, rough = Low,
// coarse = Guess; the house ghost's answers are one step less sure.
inline const char* sure_word(int ladder, bool house)
{
    const int k = ladder + (house ? 1 : 0);
    return ladder < 0 ? "None" : k <= 0 ? "High" : k == 1 ? "Medium" : k == 2 ? "Low" : "Guess";
}
inline std::string confidence_value(const Think& t)
{
    if (!t.ok) return "No answer";
    char b[64]; std::snprintf(b, sizeof b, "%s (seen %u times)", sure_word(t.level, t.house), t.total);
    return b;
}
// The situation in words (the features of the lookup): range, what the player is doing, health
inline std::string situation_words(const Think& t)
{
    static const char* const range[] = { "Point blank", "Close", "Mid range", "Mid range", "Far", "Very far" };
    const uint8_t d = t.f[jgh::fD], o = t.f[jgh::fO], p = t.f[jgh::fP];
    std::string s = d <= 5 ? range[d] : "Range unknown";
    switch (o) {
    case jgh::kLight: case jgh::kHeavy: case jgh::kSpecial: s += ", you are attacking"; break;
    case jgh::kGuard: s += ", you are guarding"; break;
    case jgh::kAir: s += ", you are in the air"; break;
    case jgh::kHit: s += ", you are being hit"; break;
    case jgh::kMove: s += ", you are moving"; break;
    case jgh::kNeutral: s += ", you are standing"; break;
    default: break;
    }
    if (p == 0) s += ", ghost low on health"; else if (p == 1) s += ", ghost behind"; else if (p == 2) s += ", even health"; else if (p == 3) s += ", ghost ahead";
    return s + ".";
}

// ---- the tester summary ------------------------------------------------------------------------------------------------------------------
inline std::string share_of(uint32_t part, uint32_t whole) { return whole ? pct(double(part) / whole) : std::string("-"); }
inline uint32_t own_of(const jgh::Stats& s) { return s.src[jgh::kSrcL0] + s.src[jgh::kSrcL1] + s.src[jgh::kSrcL2] + s.src[jgh::kSrcL3]; }
inline std::string summary_played(const jgh::Stats& s) { return share_of(own_of(s) + s.src[jgh::kSrcMistake], s.decisions); }
inline std::string summary_house(const jgh::Stats& s) { return share_of(s.src[jgh::kSrcHouse], s.decisions); }
inline std::string summary_cpu(const jgh::Stats& s) { return share_of(s.src[jgh::kSrcCpu], s.decisions); }
inline std::string summary_punished(const jgh::Stats& s) { return std::to_string(s.punished) + (s.punished == 1 ? " time" : " times"); }
// one log line for the support bundle (testers report these numbers)
inline std::string summary_line(const jgh::Stats& s, int level)
{
    char b[320];
    const double n = s.decisions ? s.decisions : 1;
    std::snprintf(b, sizeof b, "level %d (%s), decisions %u, own table %.0f%% (exact %.0f%% close %.0f%% rough %.0f%% coarse %.0f%%), house %.0f%%, cpu %.0f%%, mistakes %.0f%%, punished %u",
                  level, level_name(level), s.decisions, 100 * own_of(s) / n, 100 * s.src[0] / n, 100 * s.src[1] / n, 100 * s.src[2] / n, 100 * s.src[3] / n,
                  100 * s.src[4] / n, 100 * s.src[5] / n, 100 * s.src[6] / n, s.punished);
    return b;
}
// The local win / loss count (no J-Points, records or trophies: the owner 2026-11-29, "1v1, no rewards"). From the last situation of a
// match: the side still standing won. 0 = not known.
// GT1: end = the game's round result (jsp_fight_hash.cpp jsp_fight_end_state: 1 red = the player's team won, 2 blue = the ghost's,
// 3 time up with no winner written yet, else -1 / 0). A time-up goes to the side with more health left (a share of its own maximum).
inline int winner_of(const jgh::Obs& ghost, const jgh::Obs& player, int end = -1)
{
    if (end == 1) return 1;
    if (end == 2) return 2;
    if (!ghost.ok || !player.ok) return 0;
    if (player.hp <= 0 && ghost.hp > 0) return 2;    // the ghost won
    if (ghost.hp <= 0 && player.hp > 0) return 1;    // the player won
    if (end == 3 && ghost.hp_max > 0 && player.hp_max > 0) {
        const double g = double(ghost.hp) / ghost.hp_max, p = double(player.hp) / player.hp_max;
        return p > g ? 1 : g > p ? 2 : 0;
    }
    return 0;
}

// ---- "Record my fights": off by default; a short consent first, a second press agrees (the UX review B7: not CONSENT.md) -------------
inline constexpr const char* kConsentHelp =
    "Saves your offline fights (any mode) on this PC only; never uploaded. Online matches only with the row below. Support bundles include them. Right: agree.";
inline constexpr const char* kRecordHelp = "On: your offline fights (any mode) are saved on this PC; support bundles include them. Off any time.";
class Consent {
public:
    enum State { kOff = 0, kAsked = 1, kOn = 2 };
    explicit Consent(bool on = false) : st_(on ? kOn : kOff) {}
    State state() const { return st_; }
    bool on() const { return st_ == kOn; }
    // Left (-1), Right (+1), Cross (+2). Returns true when the saved value changes (the caller writes JSP_GHOST_RECORD).
    bool press(int dir)
    {
        if (st_ == kOff) { st_ = kAsked; return false; }                      // any press: the text first
        if (st_ == kAsked) { if (dir > 0) { st_ = kOn; return true; } st_ = kOff; return false; }   // Left: no
        st_ = kOff; return true;                                                // on -> off: one press
    }
    void forget_ask() { if (st_ == kAsked) st_ = kOff; }                      // the menu closed: not agreed
    const char* value() const { return st_ == kOn ? "On" : st_ == kAsked ? "Agree?" : "Off"; }
    const char* help() const { return st_ == kAsked ? kConsentHelp : kRecordHelp; }
private:
    State st_;
};
// GT1 (owner 2026-11-29: online matches as local ghost data, never uploaded): "Also record online matches", a second consent of the same kind
// (Right shows the text, a second Right agrees, Left is off). It writes JSP_GHOST_RECORD_ONLINE=1, is off by default, and is shown and works only
// once "Record my fights" is consented (the recorder's own gate needs both: jsp_ghost_rec.cpp jsp_ghost_net_on, read at start-up).
inline constexpr const char* kOnlineConsentHelp =
    "Also saves your online matches on this PC only, never uploaded: your moves AND your opponent's. Support bundles include them. Right: agree.";
inline constexpr const char* kOnlineHelp = "On: your online matches are saved on this PC too, from the next start. Never uploaded. Left: off.";
inline const char* online_help(const Consent& c) { return c.state() == Consent::kAsked ? kOnlineConsentHelp : kOnlineHelp; }
// the online row is usable only while the offline recording is consented
inline bool online_row(const Consent& record) { return record.on(); }

// ---- GT1: the player tag the recorder writes (recorder v2: JSP_GHOST_NAME_P1, a play_settings.txt line); shown on the Record row once on
inline std::string record_name_help(const std::string& tag)
{
    if (tag.empty()) return "On. Saved as Player 1. Name yourself: JSP_GHOST_NAME_P1=<name> in play_settings.txt.";
    return "On. Your fights are saved as " + tag.substr(0, 31) + ". Left: off.";
}

// ---- the flow: a ghost match always starts as a new standard match --------------------------------------------------------------------
// The owner 2026-11-29: "Start Ghost Match" restarts the fight in play right away as a standard match (same fighters and stage); a level
// change in a match asks "Restart the match at <level>?"; "Back to Training" restarts it with the practice rules. All three go through the
// game's own Restart row and its Yes / No box: Yes ends the pause (the request is done: commit), No brings the pause list back (dropped:
// revert). The COM row of Training's Character Select arms the ghost for the fight Stage Select starts.
// GT1, the owner's ruling: "Practice this" drills use PRACTICE rules (no KO, refill, no timer, the player's settings) while the ghost keeps
// playing slot 2, the fighters placed where the player lost; the ghost match itself stays standard. kReqDrill goes through the same Restart.
enum Req { kReqNone = 0, kReqStart = 1, kReqLevel = 2, kReqBack = 3, kReqDrill = 4 };
inline constexpr int kGameRestart = 3, kGameReselect = 4;   // the game's pause rows (Close 1, Skill table 2, Restart 3, Re-select 4, Return 5)
class Flow {
public:
    bool armed() const { return armed_; }          // a ghost is chosen for the coming fight
    bool live() const { return live_; }            // this fight is a ghost match (standard rules)
    bool drill() const { return drill_; }          // GT1: this fight is a "Practice this" drill (practice rules, the ghost plays)
    int level() const { return level_; }           // the level in play
    int next_level() const { return next_; }       // the Level row's choice
    int pending() const { return req_; }
    // the time limit the next fight must start with (seconds, 0 = Training's unlimited)
    int next_time() const
    {
        const bool ghost = (req_ == kReqBack || req_ == kReqDrill) ? false : (req_ == kReqStart || req_ == kReqLevel) ? true : armed_ && !drill_;
        return ghost ? kStandardTime : 0;
    }
    void set_next(int l) { next_ = l < 1 ? 1 : l > 4 ? 4 : l; if (!live_) level_ = next_; }
    // practice (or a drill): "Start Ghost Match" (returns the game row to do, 0 = refused)
    int start() { if (live_ || req_) return 0; req_ = kReqStart; return kGameRestart; }
    // a match: Cross on Level with another level chosen
    int restart_at() { if (!live_ || req_ || next_ == level_) return 0; req_ = kReqLevel; return kGameRestart; }
    // a match: "Back to Training"
    int back() { if (!live_ || req_) return 0; req_ = kReqBack; return kGameRestart; }
    // GT1: "Practice this" (in a match or after one; the caller checks that a report exists)
    int drill_req() { if (req_ || drill_) return 0; req_ = kReqDrill; return kGameRestart; }
    // GT1: "End drill": practice as before, no restart (the rules are practice already); true = a drill was on
    bool end_drill() { if (!drill_ || req_) return false; drill_ = false; armed_ = false; return true; }
    // the game said Yes (the pause ended after the request): the fight restarts under the new rules
    void commit()
    {
        if (req_ == kReqStart) { armed_ = true; live_ = true; drill_ = false; level_ = next_; }
        else if (req_ == kReqLevel) level_ = next_;
        else if (req_ == kReqBack) { armed_ = false; live_ = false; }
        else if (req_ == kReqDrill) { armed_ = true; live_ = false; drill_ = true; }
        req_ = kReqNone;
    }
    // the game said No (its pause list is back): nothing changes; a level choice goes back to the level in play
    void revert() { if (req_ == kReqLevel) next_ = level_; req_ = kReqNone; }
    // Character Select's COM row: Ghost on / off for the fight Stage Select starts
    void cs_arm(bool on) { armed_ = on; if (on) level_ = next_; }
    // a new fight opened from Stage Select (or the game's Fight again): a ghost match when armed
    void fight_open() { if (!req_) live_ = armed_ && !drill_; }
    // Training left (the main menu) or ghost mode refused (offline gate, 2 Players, no ghost): everything off
    void off() { armed_ = false; live_ = false; drill_ = false; req_ = kReqNone; }
private:
    bool armed_ = false, live_ = false, drill_ = false;
    int level_ = kDefaultLevel, next_ = kDefaultLevel, req_ = kReqNone;
};

// ---- the menu rows ----------------------------------------------------------------------------------------------------------------------
// Practice (a Training fight): one "Ghost" category. A ghost match: "Ghost", "What would they do?" (entered on purpose), "This Match".
enum RowId { G_GHOST = 0, G_LEVEL, G_START, G_RECORD, G_BACK, G_THINK1, G_THINK2, G_THINK3, G_SURE, G_PLAYED, G_HOUSE, G_CPU, G_PUNISH, G_WINS,
             G_VS, G_DELETE, G_LOST, G_GOTO, G_DRILL, G_ONLINE,
             G_STYLE, G_MYGHOST, G_ADV1, G_ADV2, G_ADV3, kRowIds };   // creative control (lane 5): Style: <preset>, My Ghost..., Advice 1-3   // GT1: G_VS your record against this ghost (ghost_progress.txt), G_DELETE
             // "Delete my recordings"; the after-match panel: G_LOST where you lost, G_GOTO their go-to punish, G_DRILL "Practice this"
enum Kind { kValue = 0, kAction = 1, kInfo = 2, kLocked = 3 };
// match: a ghost match is on; drill: a "Practice this" drill is on; report: a finished ghost match left its after-match panel
inline std::vector<int> rows_base(bool match, bool drill, bool report);
inline std::vector<int> rows_for(bool match, bool drill, bool report, bool online = false)
{
    std::vector<int> v = rows_base(match, drill, report);
    if (online) for (size_t i = 0; i < v.size(); i++) if (v[i] == G_RECORD) { v.insert(v.begin() + (long)i + 1, G_ONLINE); break; }
    return v;
}
// THE OWNER 2026-11-30: "i dont want the win vs loss data on the ghost showing like it did in the run i just saw". G_WINS ("Wins - losses")
// and G_VS ("Your record") are in no row list any more; ghost_progress.txt still keeps the counts (local, never shown). No win / loss
// count, record or streak is shown anywhere in the ghost screens (no_record() below cleans the advice words the same way).
inline std::vector<int> rows_base(bool match, bool drill, bool report)
{
    if (match) {
        std::vector<int> v{ G_GHOST, G_LEVEL, G_RECORD, G_BACK, G_THINK1, G_THINK2, G_THINK3, G_SURE, G_PLAYED, G_HOUSE, G_CPU, G_PUNISH };   // no G_WINS / G_VS (owner 11-30)
        if (report) { v.push_back(G_LOST); v.push_back(G_GOTO); v.push_back(G_DRILL); }   // the last match's panel (a match in play: the one before)
        return v;
    }
    if (drill) return { G_DRILL, G_START, G_BACK, G_LOST, G_GOTO, G_GHOST, G_LEVEL };   // the drill: what it is, fight for real again, end it
    if (report) return { G_START, G_LOST, G_GOTO, G_DRILL, G_GHOST, G_LEVEL, G_RECORD, G_DELETE };   // after a match: its panel first
    return { G_START, G_GHOST, G_LEVEL, G_RECORD, G_DELETE };   // the first row starts a match: Start, Down, Cross, Cross, Up, Cross
}
inline std::vector<int> rows_for(bool match) { return rows_for(match, false, false); }
// CREATIVE CONTROL (lane 5; GHOST_CREATIVE_CONTROL_DESIGN.md 10 screens 1-2): the same rows plus "Style: <preset>" and "My Ghost..." under
// Level, and up to three Advice rows in the after-match panel (n_adv = the advice lines there are, 0..3; one row shows even with none: it
// then says what is still needed). The four-argument rows_for above stays exactly as it was (GT1's screens), so nothing changes until the
// glue (lane 4) asks for these.
inline std::vector<int> rows_cc(bool match, bool drill, bool report, bool online, int n_adv)
{
    std::vector<int> v = rows_for(match, drill, report, online);
    for (size_t i = 0; i < v.size(); i++) if (v[i] == G_LEVEL) { v.insert(v.begin() + (long)i + 1, { G_STYLE, G_MYGHOST }); break; }
    if (report && !drill) {
        const int n = n_adv < 1 ? 1 : n_adv > 3 ? 3 : n_adv;
        std::vector<int> adv; for (int k = 0; k < n; k++) adv.push_back(G_ADV1 + k);
        // in a match the panel ends on Practice this (its last row); after a match Advice follows Practice this
        for (size_t i = 0; i < v.size(); i++) if (v[i] == G_DRILL) { v.insert(v.begin() + (long)i + (match ? 0 : 1), adv.begin(), adv.end()); break; }
    }
    return v;
}
inline int cat_of(int id, bool match = true)
{
    if (id == G_STYLE || id == G_MYGHOST) return 0;
    if (id >= G_ADV1 && id <= G_ADV3) return match ? 2 : 0;
    if (id == G_VS) return match ? 2 : 0;
    if (id == G_DELETE) return 0;
    if (id == G_LOST || id == G_GOTO || id == G_DRILL) return match ? 2 : 0;
    if (id == G_ONLINE) return 0;
    return id >= G_PLAYED ? 2 : id >= G_THINK1 ? 1 : 0;
}
inline int cats_for(bool match) { return match ? 3 : 1; }
inline const char* cat_name(int c) { return c == 1 ? "What would they do?" : c == 2 ? "This Match" : "Ghost"; }
inline const char* row_label(int id)
{
    switch (id) {
    case G_GHOST: return "Ghost";
    case G_LEVEL: return "Level";
    case G_START: return "Start Ghost Match";
    case G_RECORD: return "Record my fights";
    case G_BACK: return "Back to Training";
    case G_THINK1: return "Most likely";
    case G_THINK2: return "Next";
    case G_THINK3: return "Then";
    case G_SURE: return "Sure";
    case G_PLAYED: return "Played as the ghost";
    case G_HOUSE: return "House ghost filled in";
    case G_CPU: return "CPU filled in";
    case G_PUNISH: return "Learned to punish you";
    case G_DELETE: return "Delete my recordings";
    case G_LOST: return "Where you took damage";
    case G_GOTO: return "Their go-to punish";
    case G_DRILL: return "Practice this";
    case G_ONLINE: return "Also record online matches";
    case G_STYLE: return "Style";
    case G_MYGHOST: return "My Ghost...";
    case G_ADV1: return "Advice 1";
    case G_ADV2: return "Advice 2";
    case G_ADV3: return "Advice 3";
    default: return "Ghost";
    }
}
inline const char* row_help(int id)
{
    switch (id) {
    case G_GHOST: return "The installed ghosts of the opponent's fighter (the ghosts folder beside the game).";
    case G_LEVEL: return "Easy, Normal, Hard or Full.";
    case G_START: return "A ghost fights like a real player: it learned from their matches. Cross: a real match against it (KOs, timer).";
    case G_RECORD: return kRecordHelp;
    case G_BACK: return "Restarts this fight with the practice rules and your settings as they were.";
    case G_SURE: return "How much of the ghost's play this answer comes from.";
    case G_DELETE: return "Deletes every fight recording on this PC. Cross, then Cross again to confirm.";
    case G_LOST: return "Where the ghost did most of its damage to you in the last match.";
    case G_GOTO: return "The moves the ghost hit you with right after your attacks, most used first.";
    case G_DRILL: return "Cross: practice that spot against the ghost. Practice rules: no KO, health refills, no timer.";
    case G_STYLE: return "Left / Right: a style preset for this ghost. Square: use the suggestions.";
    case G_MYGHOST: return "Your ghost's style, with suggestions from your own matches. Cross: open.";
    case G_ADV1: case G_ADV2: case G_ADV3: return "From your own matches. Cross: do it. Triangle: Why?";
    default: return "This match so far. Testers: please report these numbers.";
    }
}

// ---- GT1: your record against each ghost (ghost_progress.txt beside play_settings.txt; this PC only) --------------------------------------
// One line per ghost and level: alias<TAB>character<TAB>level<TAB>wins<TAB>losses<TAB>streak<TAB>best. Unknown or bad lines are kept as they
// were (a newer game may add fields); at most kMaxProgress rows.
inline constexpr size_t kMaxProgress = 512;
struct Progress {
    struct Row { std::string alias; int character = -1, level = 0; uint32_t wins = 0, losses = 0, streak = 0, best = 0; };
    std::vector<Row> rows;
    std::vector<std::string> other;   // lines that are not rows (kept)
    static bool split_row(const std::string& l, Row* r)
    {
        std::vector<std::string> f; std::string cur;
        for (char c : l) { if (c == '\t') { f.push_back(cur); cur.clear(); } else if (c != '\r') cur += c; }
        f.push_back(cur);
        if (f.size() < 7 || !jgh::alias_ok(f[0])) return false;
        auto num = [](const std::string& x, uint32_t* v) { if (x.empty() || x.size() > 9) return false; uint32_t n = 0; for (char c : x) { if (c < '0' || c > '9') return false; n = n * 10 + uint32_t(c - '0'); } *v = n; return true; };
        uint32_t ch, lv;
        if (!num(f[1], &ch) || !num(f[2], &lv) || ch > 999 || lv < 1 || lv > 4) return false;
        if (!num(f[3], &r->wins) || !num(f[4], &r->losses) || !num(f[5], &r->streak) || !num(f[6], &r->best)) return false;
        r->alias = f[0]; r->character = int(ch); r->level = int(lv);
        return true;
    }
    static Progress parse(const std::string& text)
    {
        Progress p; size_t a = 0;
        while (a < text.size()) {
            size_t b = text.find('\n', a); if (b == std::string::npos) b = text.size();
            const std::string l = text.substr(a, b - a); a = b + 1;
            if (l.empty() || l == "\r") continue;
            Row r;
            if (l[0] != '#' && p.rows.size() < kMaxProgress && split_row(l, &r)) p.rows.push_back(r); else p.other.push_back(l);
        }
        return p;
    }
    std::string text() const
    {
        std::string t = "# J-Stars ghost record (this PC only): alias, character, level, wins, losses, streak, best streak\r\n";
        for (const std::string& l : other) if (l.rfind("# J-Stars ghost record", 0) != 0) t += l + "\r\n";
        for (const Row& r : rows) {
            char b[96]; std::snprintf(b, sizeof b, "\t%d\t%d\t%u\t%u\t%u\t%u\r\n", r.character, r.level, r.wins, r.losses, r.streak, r.best);
            t += r.alias + b;
        }
        return t;
    }
    const Row* find(const std::string& alias, int ch, int level) const
    {
        for (const Row& r : rows) if (r.alias == alias && r.character == ch && r.level == level) return &r;
        return nullptr;
    }
    // a match's result: winner 1 = the player won, 2 = the ghost won (winner_of); 0 is not counted
    void add(const std::string& alias, int ch, int level, int winner)
    {
        if (winner != 1 && winner != 2) return;
        Row* r = nullptr;
        for (Row& x : rows) if (x.alias == alias && x.character == ch && x.level == level) { r = &x; break; }
        if (!r) { if (rows.size() >= kMaxProgress) return; Row n; n.alias = alias; n.character = ch; n.level = level; rows.push_back(n); r = &rows.back(); }
        if (winner == 1) { r->wins++; r->streak++; if (r->streak > r->best) r->best = r->streak; }
        else { r->losses++; r->streak = 0; }
    }
};

// ---- GT1: style tags, worked out from the ghost's own tables when it loads (GHOST_SMART_PLAN.md 4.3; no file format change) -------------
// Counts every choice of the most exact table (L0, else L1; distance band = nibble 0 of the key) by its chunk's class, direction and presses. Up to two
// tags, the strongest first; a ghost from under kLearnMatches matches says "Learning (N matches)" instead.
inline constexpr uint32_t kLearnMatches = 10;
struct StyleCounts { double total = 0, closemid = 0, toward = 0, away = 0, far = 0, far_special = 0, guard = 0, air = 0, presses = 0; uint32_t keys = 0, flat_keys = 0; };
inline StyleCounts style_counts(const jgh::Ghost& g)
{
    StyleCounts c;
    const int lv = !g.keys[0].empty() ? 0 : 1;   // the most exact table with the full distance band (a small ghost has no L0 rows)
    for (const jgh::KeyEnt& e : g.keys[lv]) {
        const uint8_t dband = uint8_t(e.key & 0xF);
        uint32_t sum = 0, top = 0;
        for (unsigned j = 0; j < e.n; j++) {
            const jgh::Choice& ch = g.choi[e.first + j];
            if (ch.action >= g.act.size()) continue;
            const jgh::Action& a = g.act[ch.action];
            const double w = ch.count;
            sum += ch.count; if (ch.count > top) top = ch.count;
            c.total += w;
            if (dband <= 2) c.closemid += w;
            if (dband >= 4 && dband != jgh::kU) { c.far += w; if (a.cls == jgh::kSpecial) c.far_special += w; }
            const uint8_t dir = main_dir(a);
            if (dir == 1 || dir == 2 || dir == 8) c.toward += w; else if (dir >= 4 && dir <= 6) c.away += w;
            if (a.cls == jgh::kGuard) c.guard += w;
            if (a.cls == jgh::kAir) c.air += w;
            int pr = 0; uint16_t prev = 0;
            for (int i = 0; i < a.steps && i < jgh::kMaxSteps; i++) { if (a.s[i].buttons & ~prev) pr++; prev = a.s[i].buttons; }
            c.presses += w * pr;
        }
        if (sum) { c.keys++; if (top * 10 <= sum * 3) c.flat_keys++; }
    }
    return c;
}
inline std::vector<std::string> style_tags(const jgh::Ghost& g)
{
    std::vector<std::string> out;
    if (g.matches < kLearnMatches) { char b[40]; std::snprintf(b, sizeof b, "Learning (%u matches)", g.matches); out.push_back(b); return out; }
    const StyleCounts c = style_counts(g);
    if (c.total <= 0) return out;
    struct T { const char* name; double margin; };
    std::vector<T> t;   // margin = how far over its line (a share), so the strongest comes first
    if (c.closemid / c.total > 0.55 && c.toward > 1.5 * c.away) t.push_back({ "Rushdown", c.closemid / c.total - 0.55 });
    if (c.far > 0 && c.far_special / c.far > 0.35) t.push_back({ "Zoner", c.far_special / c.far - 0.35 });
    if (c.guard / c.total > 0.20) t.push_back({ "Defensive", c.guard / c.total - 0.20 });
    if (c.air / c.total > 0.15) t.push_back({ "Aerial", c.air / c.total - 0.15 });
    if (c.presses / c.total > 3.0) t.push_back({ "Combo", (c.presses / c.total - 3.0) / 3.0 });
    if (c.keys && double(c.flat_keys) / c.keys > 0.5) t.push_back({ "Wild", double(c.flat_keys) / c.keys - 0.5 });
    std::stable_sort(t.begin(), t.end(), [](const T& a, const T& b) { return a.margin > b.margin; });
    for (size_t i = 0; i < t.size() && i < 2; i++) out.push_back(t[i].name);
    if (out.empty()) out.push_back("All-round");
    return out;
}
inline std::string tags_text(const std::vector<std::string>& v) { std::string s; for (const std::string& x : v) { if (!s.empty()) s += ", "; s += x; } return s; }

// ---- GT1: the one-card explainer (GHOST_SMART_PLAN.md 4.2): shown the first time the Ghost category is opened, then on its Help row --------
inline constexpr const char* kExplain[3] = {
    "A ghost plays like a real player. It learned from their recorded fights.",
    "It reacts like a person: it can be late, it has habits, and it learns what you punish.",
    "Ghosts run offline only. Nothing is uploaded." };
inline constexpr const char* kExplainSeen = "# explainer seen";   // a line in ghost_progress.txt (kept by Progress as an "other" line)
inline bool explainer_seen(const Progress& p)
{
    for (std::string l : p.other) { while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back(); if (l == kExplainSeen) return true; }
    return false;
}
inline void mark_explainer_seen(Progress* p) { if (!explainer_seen(*p)) p->other.push_back(kExplainSeen); }

// ---- GT1: the first-time flow (GHOST_SMART_PLAN.md 4.1): Start, then Cross on Ghost (the menu opens on it the first time), Cross on
// "Fight <alias> (Normal)", Cross on the game's Restart box: GT0 moves that box's cursor from No to Yes once for a ghost request ---------
inline std::string fight_label(const std::string& alias, int level)
{
    std::string a = alias.substr(0, 12);
    return "Fight " + a + " (" + level_name(level) + ")";
}
// The box is watched through its own cursor (the pause layer's row): Up is held from kNudgeFromMs after the box shows until the cursor
// leaves the row it opened on (No), then never again for this request. Run g6 showed that a fixed poll count misses the box.
inline constexpr unsigned kNudgeFromMs = 250, kNudgeToMs = 1500;
struct BoxNudge {
    bool seen = false, done = false; int row0 = 0; unsigned t0 = 0;
    void reset() { *this = BoxNudge(); }
    // now_ms: a clock; box_up: the game's Yes / No box is the top layer; row: its cursor. Returns the button to add (0x0010 Up) or 0.
    uint16_t poll(unsigned now_ms, bool box_up, int row)
    {
        if (!box_up || done) return 0;
        if (!seen) { seen = true; row0 = row; t0 = now_ms; return 0; }
        if (row != row0) { done = true; return 0; }
        const unsigned dt = now_ms - t0;
        if (dt > kNudgeToMs) { done = true; return 0; }
        return dt >= kNudgeFromMs ? uint16_t(0x0010) : uint16_t(0);
    }
};

// SGM (test17 blocker, walkthrough 11-30): the game's Yes is SEEN, not guessed. Cross pressed (its rising edge, on Player 1's pad read the
// game gets) while the Restart box is the pause's top layer with its cursor on Yes is the Yes: the request commits right then, before the
// game runs its restart, so the restarted fight already has the ghost armed and the standard rules. Committed 400 ms after the pause went
// (the old guess), the commit came after the game's restart, and the reload watch, started late, saw no reload and undid the ghost match
// after 15 s (4 of 4 runs; the one success, pre1, had committed early, before the Cross). The pause-gone guess stays as a fallback.
inline constexpr int kBoxYes = 1, kBoxNo = 2;   // the Yes / No box's rows (row 0 is its title; it opens on No)
struct YesEdge {
    bool held = true;   // a Cross already down when the watch starts is not a press (the press that asked the request)
    void reset() { held = true; }
    // box_up: the Yes / No box is the top layer (pause depth 1); row: its cursor; buttons: the pad word the game is given
    bool poll(bool box_up, int row, uint16_t buttons)
    {
        const bool c = (buttons & 0x4000u) != 0, edge = c && !held;
        held = c;
        return edge && box_up && row == kBoxYes;
    }
};

// SGM: the game's Restart in Training does not reload the fight: it puts the fighters back on their spawn points (and full health) in
// place, inside the pause's last frames (jsp_game.cpp's Turn-based note). So the proof of a Restart is the fighters, not the HUD: taken at
// the seen Yes (the pause holds them still) and again on the first running tick after the pause, a fighter put kResetMove or more away,
// or one whose health went back up to its maximum from below, is the Restart.
struct FighterSnap { int n = 0; int32_t hp[4] = {}, mx[4] = {}; float x[4] = {}, z[4] = {}; };
inline constexpr float kResetMove = 0.5f;
inline bool fight_reset(const FighterSnap& a, const FighterSnap& b)
{
    if (a.n <= 0 || a.n != b.n) return false;
    for (int i = 0; i < a.n && i < 4; i++) {
        if (a.mx[i] > 0 && a.hp[i] < a.mx[i] && b.hp[i] >= b.mx[i]) return true;
        const float dx = b.x[i] - a.x[i], dz = b.z[i] - a.z[i];
        if (dx * dx + dz * dz >= kResetMove * kResetMove) return true;
    }
    return false;
}

// A Restart request's guessed Yes is confirmed by the fight's reload. FIX (walkthrough 11-30, "no fight reload 8 s after Yes" on a good
// Start Ghost Match): the reload's HUD blink can come before the guess is committed (the pause must stay away 400 ms first) or fall inside
// a load that stops the ticks, and an 8 s wall-clock window then undid a match that had started. The watch starts when the pause goes;
// the HUD away on any tick, or a tick gap of kStallMs (the game was loading), is the reload. Undo only after the fight ran on, unpaused,
// for kUndoTicks ticks AND kUndoMs since the pause went (a slow PC or disc load never undoes a real restart).
struct RestartWatch {
    static constexpr unsigned long long kStallMs = 1000, kUndoMs = 15000;
    static constexpr unsigned kUndoTicks = 600;
    bool on = false, reloaded = false; unsigned long long since = 0, last = 0; unsigned steady = 0;
    void begin(unsigned long long now) { on = true; reloaded = false; since = last = now; steady = 0; }
    void stop() { *this = RestartWatch(); }
    void see(unsigned long long now, bool fight, bool paused)   // every tick while on
    {
        if (!on) return;
        // SGM: the watch can start at the seen Yes, with the pause still up, and the HUD is not drawn under a pause: a paused tick's
        // "no HUD" is not the reload (a stall still is)
        if ((!fight && !paused) || now - last >= kStallMs) reloaded = true;
        else if (!paused) steady++;
        last = now;
    }
    bool undo_due(unsigned long long now) const { return on && !reloaded && steady >= kUndoTicks && now - since >= kUndoMs; }
};

// ---- GT1: the after-match panel: where you lost, their go-to punishes, and the spot "Practice this" puts you in ------------------------
// Fed every tick of a ghost match. A hit run starts when the player's health drops after kQuiet ticks without a drop and lasts until
// kQuiet quiet ticks again. Its spot is the situation kBack ticks before it began (range band, what the player was doing); it is a
// punish when the player was attacking then. Its move is the ghost's action at the run's start.
inline constexpr int kQuiet = 20, kBack = 8;
inline int band_of(int d) { return d <= 1 ? 0 : d <= 3 ? 1 : 2; }   // D (0-5) -> close, mid, far
inline const char* band_name(int b) { return b == 0 ? "Close" : b == 1 ? "Mid range" : "Far"; }
inline const char* doing_name(int o)
{
    switch (o) {
    case jgh::kLight: case jgh::kHeavy: case jgh::kSpecial: return "attacking";
    case jgh::kGuard: return "guarding";
    case jgh::kAir: return "in the air";
    case jgh::kMove: return "moving";
    case jgh::kNeutral: return "standing";
    case jgh::kHit: return "already hit";
    default: return "";
    }
}
inline bool attacking(int o) { return o == jgh::kLight || o == jgh::kHeavy || o == jgh::kSpecial; }
struct PunishMove { std::string words; uint32_t times = 0, damage = 0; };
struct Report {
    bool have = false;
    uint32_t damage = 0, runs = 0, punish_runs = 0;   // damage the player took (health points), hit runs, of them punishes
    int band = -1, doing = jgh::kU;                   // the spot with the most damage
    uint32_t spot_damage = 0;
    std::vector<PunishMove> punishes;                 // most used first (at most 3)
};
class MatchLog {
public:
    void reset() { *this = MatchLog(); }
    // f: this tick's lookup features (jgh::features: fD range, fO what the player is doing); ghost: the ghost's action now (nullptr none);
    // player_hp: the player's health now
    void tick(const uint8_t f[jgh::kFeats], const jgh::Action* ghost, int32_t player_hp)
    {
        ring_[at_] = Snap{ (uint8_t)band_of(f[jgh::fD]), f[jgh::fO] }; at_ = (at_ + 1) % kRing; if (n_ < kRing) n_++;
        if (have_hp_ && player_hp < last_hp_) {
            const uint32_t dmg = (uint32_t)(last_hp_ - player_hp);
            if (quiet_ >= kQuiet || !in_run_) {   // a new hit run
                const Snap s = n_ > kBack ? ring_[(at_ + kRing - 1 - kBack) % kRing] : ring_[(at_ + kRing - n_) % kRing];
                run_band_ = s.band; run_doing_ = s.doing; in_run_ = true; runs_++;
                run_punish_ = attacking(s.doing);
                run_move_.clear();
                if (ghost) { Reply r; r.cls = ghost->cls; r.dir = main_dir(*ghost); describe(*ghost, &r); run_move_ = reply_words(r); }
                if (run_punish_) punish_runs_++;
                if (run_punish_ && !run_move_.empty()) { PunishMove& p = move(run_move_); p.times++; }
            }
            spot_[run_band_ % 3][run_doing_ & 15] += dmg; damage_ += dmg;
            if (run_punish_ && !run_move_.empty()) move(run_move_).damage += dmg;
            quiet_ = 0;
        } else if (in_run_ && ++quiet_ >= kQuiet) in_run_ = false;
        if (player_hp > last_hp_ && have_hp_) in_run_ = false;   // a refill (practice) ends a run
        last_hp_ = player_hp; have_hp_ = true;
    }
    Report report() const
    {
        Report r; r.damage = damage_; r.runs = runs_; r.punish_runs = punish_runs_; r.have = runs_ > 0;
        for (int b = 0; b < 3; b++) for (int o = 0; o < 16; o++) if (spot_[b][o] > r.spot_damage) { r.spot_damage = spot_[b][o]; r.band = b; r.doing = o; }
        std::vector<PunishMove> v = moves_;
        std::stable_sort(v.begin(), v.end(), [](const PunishMove& a, const PunishMove& b) { return a.times != b.times ? a.times > b.times : a.damage > b.damage; });
        if (v.size() > 3) v.resize(3);
        r.punishes = v;
        return r;
    }
private:
    static constexpr int kRing = 16;
    struct Snap { uint8_t band = 0, doing = jgh::kU; };
    PunishMove& move(const std::string& w) { for (PunishMove& p : moves_) if (p.words == w) return p; moves_.push_back(PunishMove{ w, 0, 0 }); return moves_.back(); }
    Snap ring_[kRing]; int at_ = 0, n_ = 0;
    int32_t last_hp_ = 0; bool have_hp_ = false;
    int quiet_ = 0; bool in_run_ = false, run_punish_ = false; int run_band_ = 0, run_doing_ = jgh::kU; std::string run_move_;
    uint32_t spot_[3][16] = {}, damage_ = 0, runs_ = 0, punish_runs_ = 0;
    std::vector<PunishMove> moves_;
};
// the panel's words
inline std::string lost_value(const Report& r)
{
    if (!r.have || r.band < 0) return "No damage taken";
    const char* d = doing_name(r.doing);
    return std::string(band_name(r.band)) + (*d ? std::string(", ") + d : std::string());
}
inline std::string lost_help(const Report& r)
{
    if (!r.have || r.band < 0) return "The ghost did not hit you in the last match.";
    char b[200];
    std::snprintf(b, sizeof b, "%s of the damage you took came %s%s%s. Practice this puts you there.", share_of(r.spot_damage, r.damage).c_str(),
                  r.band == 0 ? "up close" : r.band == 1 ? "at mid range" : "from far away", *doing_name(r.doing) ? " while you were " : "", doing_name(r.doing));
    return b;
}
inline std::string goto_value(const Report& r)
{
    if (r.punishes.empty()) return r.have ? "No punishes seen" : "-";
    char b[64]; std::snprintf(b, sizeof b, "%s (%ux)", r.punishes[0].words.substr(0, 16).c_str(), r.punishes[0].times);
    return b;
}
inline std::string goto_help(const Report& r)
{
    if (r.punishes.empty()) return "The ghost did not punish your attacks in the last match.";
    std::string s = "After your attacks it hit back with: ";
    for (size_t i = 0; i < r.punishes.size(); i++) { if (i) s += ", "; s += r.punishes[i].words + " (" + std::to_string(r.punishes[i].times) + "x)"; }
    return s + ".";
}
// The drill's spot: where the fighters are put (train_opt_reset: 3 the CPU comes close to Player 1, 1 the start positions)
struct Drill { bool ok = false; int band = -1, doing = jgh::kU; int place = 1; std::string text; };
inline Drill drill_of(const Report& r)
{
    Drill d;
    if (!r.have || r.band < 0) return d;
    d.ok = true; d.band = r.band; d.doing = r.doing; d.place = r.band == 0 ? 3 : 1;
    d.text = lost_value(r);
    if (!r.punishes.empty()) d.text += ", vs " + r.punishes[0].words;
    return d;
}
inline std::string drill_value(const Report& r, bool on) { const Drill d = drill_of(r); return on ? std::string("On") : d.ok ? std::string("Cross") : std::string("Nothing yet"); }
inline std::string drill_help(const Report& r, bool on)
{
    const Drill d = drill_of(r);
    if (on) return "Drill: " + d.text + ". Practice rules. Select + Triangle brings the ghost close again. Start Ghost Match fights for real.";
    if (!d.ok) return "Finish a ghost match first: the drill puts you where you took the most damage.";
    return "Cross: practice " + d.text + ". Practice rules: no KO, health refills, no timer. The ghost keeps playing.";
}

}  // namespace jgt
// CREATIVE CONTROL (lane 5): the after-match panel's advice (lane 1) and the ghost's tuning (lane 2). Included here, after everything above,
// so neither header may need jgt::Panel or anything below this line (they do not include this header).
#include "jsp_ghost_tune.h"
#include "jsp_ghost_advice.h"
namespace jgt {

// ---- CREATIVE CONTROL (lane 5): the style presets (design section 3; the slider values are jgp::preset_steps, lane 3) ----------------------
inline constexpr int kPresets = 7, kSimplePresets = 5;   // the first five are the Simple page's (Zoner and Wild come with Advanced, next version)
inline constexpr const char* kPresetIds[kPresets] = { "like_me", "my_best", "more_aggressive", "defensive", "combo_heavy", "zoner", "wild" };
inline int preset_index(const std::string& id) { for (int i = 0; i < kPresets; i++) if (id == kPresetIds[i]) return i; return -1; }   // -1: custom
inline const char* preset_name(const std::string& id)
{
    static const char* const n[kPresets] = { "Like me", "My best", "More aggressive", "Defensive", "Combo heavy", "Zoner", "Wild" };
    const int i = preset_index(id);
    return i >= 0 ? n[i] : id.empty() ? n[0] : "Custom";
}
// the help bar's limit (design 7.6): a help line or headline never runs past 90 ASCII letters; longer text is cut at a word with "..."
inline constexpr size_t kTipMax = 90;
inline std::string tip(std::string s, size_t max = kTipMax)
{
    for (char& c : s) if ((unsigned char)c < 32 || (unsigned char)c > 126) c = (c == '\n' || c == '\t') ? ' ' : '?';
    if (s.size() <= max) return s;
    size_t cut = s.rfind(' ', max - 3);
    if (cut == std::string::npos || cut < max / 2) cut = max - 3;
    while (cut > 0 && (s[cut - 1] == ',' || s[cut - 1] == ' ' || s[cut - 1] == ':')) cut--;
    return s.substr(0, cut) + "...";
}
// The owner's rule above for words that come from elsewhere (lane 1's advice sides and headlines): "your 4 wins" / "your 5 losses" (a win /
// loss count) become "your stronger matches" / "your tougher matches" (never a won / lost word); the play numbers ("31 %", "41 of 340") stay.
inline std::string no_record(std::string s)
{
    struct R { const char* w; const char* with; };
    static const R rs[] = { { " wins", "your stronger matches" }, { " losses", "your tougher matches" }, { " win", "your stronger match" }, { " loss", "your tougher match" } };
    for (size_t at = 0; at < s.size(); at++) {
        // "your <digits> wins" (also "in your 6 wins")
        if (s.compare(at, 5, "your ") != 0) continue;
        size_t k = at + 5; while (k < s.size() && s[k] >= '0' && s[k] <= '9') k++;
        if (k == at + 5) continue;
        for (const R& r : rs) {
            const size_t n = std::strlen(r.w);
            if (s.compare(k, n, r.w) == 0 && (k + n == s.size() || !std::isalpha((unsigned char)s[k + n]))) { s.replace(at, k + n - at, r.with); break; }
        }
    }
    // "wins vs losses" / "N - M" records are never built here; "Wins - losses" never appears (no row)
    return s;
}
inline std::string pct_word(double p) { char b[16]; std::snprintf(b, sizeof b, "%d%%", int(std::floor(std::clamp(p, 0.0, 1.0) * 100.0 + 0.5))); return b; }

// ---- GT1: the ghost screens' data in one place, for the menu painter (lane menu-a) ----------------------------------------------------------
struct Panel {
    bool match = false;             // a ghost match is on
    std::string alias; int level = kDefaultLevel; uint32_t matches = 0; bool house = false;
    std::vector<std::string> tags;  // style tags (or "Learning (N matches)")
    Think think;                    // "What would they do here?" now
    jgh::Stats stats;               // this match's numbers
    bool have_vs = false; Progress::Row vs;   // your record against this ghost at this level
    bool explainer_due = false;     // show the one-card explainer now (first time)
    std::string fight_label;        // "Fight <alias> (Normal)"
    // GT1: the after-match panel (the last finished ghost match) and the drill
    bool have_report = false; Report report;   // where you lost (report.band / doing / spot_damage of damage), their go-to punishes
    std::string lost, lost_help, go_to, go_to_help;   // the same, in the rows' words
    bool drill = false; Drill drill_spot;      // a "Practice this" drill is on / the spot it uses
    int result = 0;                 // the last match: 1 you won, 2 the ghost won, 0 unknown or a draw
    int end_state = -1;             // its round result word (1 red won, 2 blue won, 3 time up)
    // CREATIVE CONTROL (lane 5 adds, lane 4 fills in jsp_ghost_gt_panel2): the advice from the player's own matches (lane 1's top lines,
    // at most 3 shown), what is still waiting for data, how much of the ghost is still the player (lane 2), and the style preset in use
    std::vector<jga::Advice> advice; std::vector<jga::Waiting> waiting; jgh::Likeness like; std::string preset;
};

// ---- CREATIVE CONTROL (lane 5): the after-match panel's Advice rows and the Ghost category's Style / My Ghost rows, in the rows' words ----
// the advice's situation for a row label: the headline up to its first ':' ("Close range"), else "Advice N"
inline std::string advice_label(const jga::Advice& a, int i)
{
    const size_t c = a.headline.find(':');
    if (c != std::string::npos && c > 2 && c <= 24) return no_record(a.headline.substr(0, c));
    return "Advice " + std::to_string(i + 1);
}
inline bool advice_row(const Panel& p, int i) { return i >= 0 && i < (int)p.advice.size() && i < 3; }
inline std::string adv_label(const Panel& p, int i)
{
    if (advice_row(p, i)) return advice_label(p.advice[size_t(i)], i);
    return i == 0 ? std::string("Advice") : "Advice " + std::to_string(i + 1);
}
// the value column (about 22 letters): the action ("Practice: close guard"), or what is still needed
inline std::string adv_value(const Panel& p, int i)
{
    if (advice_row(p, i)) { const jga::Advice& a = p.advice[size_t(i)]; return tip(a.action_word.empty() ? std::string("Why? Triangle") : a.action_word, 26); }
    if (i == 0 && !p.waiting.empty()) { const jga::Waiting& w = p.waiting[0]; return std::to_string(w.have) + " of " + std::to_string(w.need) + " seen"; }
    return i == 0 ? "Not enough data yet" : "-";
}
inline std::string adv_help(const Panel& p, int i)
{
    if (advice_row(p, i)) return tip(no_record(p.advice[size_t(i)].headline));
    if (i == 0 && !p.waiting.empty()) return tip(no_record(p.waiting[0].text));
    return "Advice comes from your own matches. Play a few more ghost matches to see it.";
}
inline int adv_kind(const Panel& p, int i) { return advice_row(p, i) ? kAction : kInfo; }
// the extra buttons a row takes (feat_training_menu.cpp names them on the guide strip): 1 Square, 2 Triangle, 4 Select
enum RowKeys { kKeySquare = 1, kKeyTriangle = 2, kKeySelect = 4 };
inline int row_keys(const Panel& p, int id)
{
    if (id >= G_ADV1 && id <= G_ADV3) { const int i = id - G_ADV1; if (!advice_row(p, i)) return 0; return kKeyTriangle | (!p.advice[size_t(i)].ghost_word.empty() ? kKeySquare : 0); }
    if (id == G_STYLE) return kKeySquare;
    return 0;
}
inline std::string style_value(const Panel& p) { return preset_name(p.preset); }
inline std::string style_help(const Panel& p)
{
    std::string s = std::string(preset_name(p.preset)) + ". Original play " + pct_word(p.like.still_you) + ". Left / Right: preset. Square: use suggested.";
    return tip(s);
}
inline std::string myghost_help(const Panel& p)
{
    if (!p.advice.empty()) return tip("Your ghost's style. " + std::to_string(p.advice.size()) + " suggestion" + (p.advice.size() == 1 ? "" : "s") + " from your own matches. Cross: open.");
    return row_help(G_MYGHOST);
}

// ---- GT1: a two-press confirm (Delete my recordings): the first Cross asks, a second Cross does it; anything else forgets the ask -------
class Confirm {
public:
    bool asked() const { return asked_; }
    // true = do it now
    bool press(int dir) { if (dir != 2) { asked_ = false; return false; } if (!asked_) { asked_ = true; return false; } asked_ = false; return true; }
    void forget() { asked_ = false; }
private:
    bool asked_ = false;
};
inline std::string delete_value(int files, bool asked)
{
    if (files <= 0) return "None on this PC";
    char b[48];
    if (asked) std::snprintf(b, sizeof b, "Delete %d? Cross", files);
    else std::snprintf(b, sizeof b, "%d recording%s", files, files == 1 ? "" : "s");
    return b;
}

// ---- REBUILD MY GHOST (the owner 2026-11-30: "can you try to make it right now?"; design 2.4): the words of the Workshop's Rebuild row,
// its confirm card, the progress card (Model screen 3) and the result card. Plain numbers in, ASCII words out (help lines <= 90 letters).
// Only the player's own play is ever counted here: matches used, how many were online, how much the ghost changed, how much of the game
// it answers. NEVER a win / loss count or record (owner 2026-11-30): no result is taken in, so none can be shown.
inline constexpr int kRebuildMin = 5;          // matches with the ghost's fighter before a rebuild (design 10A.5: "Needs 5 matches: 3 so far")
inline constexpr int kRebuildShortSecs = 45;   // shorter matches are quits, left out (design 2.2's default = jgp::Selection::short_secs)
inline const char* rebuild_label() { return "Rebuild my ghost"; }
inline std::string count_word(int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); }
// the row's value (about 22 letters)
inline std::string rebuild_value(int usable, bool locked)
{
    if (locked) return "After this match";
    if (usable < kRebuildMin) return "Needs " + std::to_string(kRebuildMin - std::max(0, usable)) + " more";
    return count_word(usable, "match", "matches");
}
// "Needs 5 matches with Goku: 3 so far. Play 2 more with Record my fights on."
inline std::string rebuild_need_words(int usable, const std::string& fighter, bool recording_on)
{
    const int have = std::max(0, usable), more = std::max(0, kRebuildMin - have);
    std::string s = "Needs " + std::to_string(kRebuildMin) + " matches" + (fighter.empty() ? std::string() : " with " + fighter) + ": " +
                    std::to_string(have) + " so far. Play " + std::to_string(more) + " more";
    s += recording_on ? "." : " with Record my fights on.";
    return tip(s);
}
// the row's help line
inline std::string rebuild_help(int usable, int online, bool locked, const std::string& fighter, bool recording_on)
{
    if (locked) return "Rebuild between matches: your ghost is playing this one.";
    if (usable < kRebuildMin) return rebuild_need_words(usable, fighter, recording_on);
    std::string s = "Learns again from your " + count_word(usable, "match", "matches");
    if (online > 0) s += " (" + std::to_string(online) + " online)";
    return tip(s + ". Your old ghost and your edits are kept.");
}
// the progress steps of jgb::Progress (0 read, 1 count, 2 check, 3 done, -1 failed)
inline std::string rebuild_step_words(int step, int done, int total, bool stopping)
{
    if (stopping && step >= 0 && step < 3) return "Stopping...";
    switch (step) {
    case 0: return total > 0 ? "Reading " + std::to_string(std::clamp(done, 0, total)) + " of " + count_word(total, "match", "matches") : std::string("Reading your matches");
    case 1: return "Counting what you do in each spot";
    case 2: return "Checking the new ghost plays like you";
    case 3: return "Done";
    default: return "Stopped";
    }
}
// the bar's fill, 0..1, over the whole rebuild (reading takes most of the time)
inline double rebuild_fill(int step, int done, int total)
{
    static const double from[4] = { 0.0, 0.60, 0.85, 1.0 };
    if (step < 0) return 0;
    if (step >= 3) return 1;
    const double in = total > 0 ? std::clamp(double(done) / total, 0.0, 1.0) : 0.0;
    return from[step] + (from[step + 1] - from[step]) * in;
}
// the result card's lines: "Learned from 31 of your matches, 12 of them online."
inline std::string rebuild_used_words(uint32_t matches, uint32_t online)
{
    std::string s = "Learned from " + std::to_string(matches) + " of your matches";
    if (online > 0 && online >= matches) s += matches == 1 ? ", online." : ", all online.";
    else if (online > 0) s += ", " + std::to_string(online) + " of them online.";
    else s += ".";
    return tip(s);
}
// changed: 0..1, the share of its choices that are new (jgw::ghost_change); < 0 = no old ghost to compare
inline std::string rebuild_change_words(double changed)
{
    if (changed < 0) return "Your ghost is new: there was no old one to compare.";
    const std::string p = pct_word(changed);
    if (changed < 0.05) return "It hardly changed: " + p + " of its choices are new.";
    if (changed < 0.20) return "It changed a little: " + p + " of its choices are new.";
    if (changed < 0.45) return "It changed a fair bit: " + p + " of its choices are new.";
    return "It changed a lot: " + p + " of its choices are new.";
}
// "6 more matches than the last build." / "1 fewer match than the last build." ("" when the old ghost's count is not known)
inline std::string rebuild_since_words(uint32_t before, uint32_t after)
{
    if (!before) return "";
    const int d = int(after) - int(before);
    if (!d) return "The same number of matches as the last build.";
    const int n = d > 0 ? d : -d;
    return std::to_string(n) + (d > 0 ? " more " : " fewer ") + (n == 1 ? "match" : "matches") + " than the last build.";
}
// design 2.4's eval line (coverage / cpu_fill 0..1; both 0 = the builder gave none: no line)
inline std::string rebuild_cover_words(double coverage, double cpu_fill)
{
    if (coverage <= 0 && cpu_fill <= 0) return "";
    return "It answers " + pct_word(coverage) + " of situations itself. The CPU fills in " + pct_word(cpu_fill) + ".";
}
// a failure, in plain words (why: the builder's own reason)
inline std::string rebuild_fail_words(const std::string& why)
{
    if (why.empty()) return "Your ghost could not be rebuilt.";
    return tip("Not rebuilt: " + why + (why.back() == '.' ? "" : "."));
}

}  // namespace jgt
