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
#include <cstdint>
#include <cstdio>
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
    TrainState leave() { on_ = false; return saved_; }
    const TrainState& saved() const { return saved_; }
private:
    bool on_ = false;
    TrainState saved_;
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
struct Reply { int action = -1; int cls = jgh::kU; uint8_t dir = 0; uint16_t count = 0; double share = 0; };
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
        all.push_back(r); sum += c.count;
    }
    t.total = e->total;
    std::stable_sort(all.begin(), all.end(), [](const Reply& a, const Reply& b) { return a.count > b.count; });
    for (size_t i = 0; i < all.size() && t.n < 3; i++) { all[i].share = sum ? double(all[i].count) / sum : 0; t.r[t.n++] = all[i]; }
    return t;
}
// A reply in plain words, from its class and its stick (relative to the line to the opponent: 1 toward, 5 away, 3 / 7 the sides)
inline std::string reply_words(const Reply& r)
{
    const bool in = r.dir == 1 || r.dir == 2 || r.dir == 8, out = r.dir >= 4 && r.dir <= 6, side = r.dir == 3 || r.dir == 7;
    switch (r.cls) {
    case jgh::kNeutral: return "Wait";
    case jgh::kMove: return in ? "Dash in" : out ? "Back off" : side ? "Circle" : "Move";
    case jgh::kLight: return in ? "Rush light" : "Light attack";
    case jgh::kHeavy: return "Heavy attack";
    case jgh::kSpecial: return "Special";
    case jgh::kAir: return "Jump";
    case jgh::kGuard: return "Guard";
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
inline int winner_of(const jgh::Obs& ghost, const jgh::Obs& player)
{
    if (!ghost.ok || !player.ok) return 0;
    if (player.hp <= 0 && ghost.hp > 0) return 2;    // the ghost won
    if (ghost.hp <= 0 && player.hp > 0) return 1;    // the player won
    return 0;
}

// ---- "Record my fights": off by default; a short consent first, a second press agrees (the UX review B7: not CONSENT.md) -------------
inline constexpr const char* kConsentHelp =
    "Saves offline fights (any mode) on this PC. Never online. Support bundles include them. Right: agree.";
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
enum Req { kReqNone = 0, kReqStart = 1, kReqLevel = 2, kReqBack = 3 };
inline constexpr int kGameRestart = 3, kGameReselect = 4;   // the game's pause rows (Close 1, Skill table 2, Restart 3, Re-select 4, Return 5)
class Flow {
public:
    bool armed() const { return armed_; }          // a ghost is chosen for the coming fight
    bool live() const { return live_; }            // this fight is a ghost match (standard rules)
    int level() const { return level_; }           // the level in play
    int next_level() const { return next_; }       // the Level row's choice
    int pending() const { return req_; }
    // the time limit the next fight must start with (seconds, 0 = Training's unlimited)
    int next_time() const
    {
        const bool ghost = req_ == kReqBack ? false : (req_ == kReqStart || req_ == kReqLevel) ? true : armed_;
        return ghost ? kStandardTime : 0;
    }
    void set_next(int l) { next_ = l < 1 ? 1 : l > 4 ? 4 : l; if (!live_) level_ = next_; }
    // practice: "Start Ghost Match" (returns the game row to do, 0 = refused)
    int start() { if (live_ || req_) return 0; req_ = kReqStart; return kGameRestart; }
    // a match: Cross on Level with another level chosen
    int restart_at() { if (!live_ || req_ || next_ == level_) return 0; req_ = kReqLevel; return kGameRestart; }
    // a match: "Back to Training"
    int back() { if (!live_ || req_) return 0; req_ = kReqBack; return kGameRestart; }
    // the game said Yes (the pause ended after the request): the fight restarts under the new rules
    void commit()
    {
        if (req_ == kReqStart) { armed_ = true; live_ = true; level_ = next_; }
        else if (req_ == kReqLevel) level_ = next_;
        else if (req_ == kReqBack) { armed_ = false; live_ = false; }
        req_ = kReqNone;
    }
    // the game said No (its pause list is back): nothing changes; a level choice goes back to the level in play
    void revert() { if (req_ == kReqLevel) next_ = level_; req_ = kReqNone; }
    // Character Select's COM row: Ghost on / off for the fight Stage Select starts
    void cs_arm(bool on) { armed_ = on; if (on) level_ = next_; }
    // a new fight opened from Stage Select (or the game's Fight again): a ghost match when armed
    void fight_open() { if (!req_) live_ = armed_; }
    // Training left (the main menu) or ghost mode refused (offline gate, 2 Players, no ghost): everything off
    void off() { armed_ = false; live_ = false; req_ = kReqNone; }
private:
    bool armed_ = false, live_ = false;
    int level_ = kDefaultLevel, next_ = kDefaultLevel, req_ = kReqNone;
};

// ---- the menu rows ----------------------------------------------------------------------------------------------------------------------
// Practice (a Training fight): one "Ghost" category. A ghost match: "Ghost", "What would they do?" (entered on purpose), "This Match".
enum RowId { G_GHOST = 0, G_LEVEL, G_START, G_RECORD, G_BACK, G_THINK1, G_THINK2, G_THINK3, G_SURE, G_PLAYED, G_HOUSE, G_CPU, G_PUNISH, G_WINS,
             G_VS, G_DELETE, kRowIds };   // GT1: G_VS your record against this ghost (ghost_progress.txt), G_DELETE "Delete my recordings"
enum Kind { kValue = 0, kAction = 1, kInfo = 2, kLocked = 3 };
inline std::vector<int> rows_for(bool match)
{
    if (match) return { G_GHOST, G_LEVEL, G_RECORD, G_BACK, G_THINK1, G_THINK2, G_THINK3, G_SURE, G_PLAYED, G_HOUSE, G_CPU, G_PUNISH, G_WINS, G_VS };
    return { G_START, G_GHOST, G_LEVEL, G_VS, G_RECORD, G_DELETE };   // the first row starts a match: Start, Down, Cross, Cross, Up, Cross
}
inline int cat_of(int id, bool match = true)
{
    if (id == G_VS) return match ? 2 : 0;
    if (id == G_DELETE) return 0;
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
    case G_WINS: return "Wins - losses";
    case G_VS: return "Your record";
    case G_DELETE: return "Delete my recordings";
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
    case G_WINS: return "Your wins and losses against ghosts this session. No J-Points or records.";
    case G_VS: return "Your wins and losses against this ghost at this level, kept on this PC (ghost_progress.txt).";
    case G_DELETE: return "Deletes every fight recording on this PC. Cross, then Cross again to confirm.";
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
inline std::string vs_value(const Progress::Row* r)
{
    if (!r) return "No matches yet";
    char b[64]; std::snprintf(b, sizeof b, "%u - %u, best run %u", r->wins, r->losses, r->best);
    return b;
}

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
};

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

}  // namespace jgt
