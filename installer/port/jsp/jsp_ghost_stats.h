// jsp_ghost_stats.h -- ENHANCEMENT (offline only): ghost creative control, lane 1 (GHOST_CREATIVE_CONTROL_DESIGN.md section 7.1 and L.2).
// The per-match counters the suggestion engine (jsp_ghost_advice.h) reads, and their file ghost_stats.txt. Pure: no game or runtime calls,
// so installer/tools/ghost_advice_test.cpp runs it on the host. installer/tools/ghost_stats.py computes the same counters from recordings
// (the shared vectors installer/tools/ghost_stats_vectors.csv keep the two equal).
//
// Two feeds, one counter:
//   - a ghost match: the glue (feat_ghost_training.cpp, lane 4) calls MatchStats::tick every fight tick with the same values it gives
//     jgt::MatchLog (the lookup features, both classes, both healths), then finish() once at the end, then StatsFile::add(MatchLine);
//   - a recording (run/ghost_rec/*.csv, jsp_ghost_rec.h formats 1-3): parse_recording + recording_ticks turn its rows into the same
//     Ticks (the player = the recorded local slot, the "ghost" = its main opponent), so any mode's play counts.
// Only counts are kept (no inputs, no positions, no names: owner ruling 13.R.2). A recording's "# player" tags are never read, and an
// opponent-side recording ("# side opponent") is refused: it is the other player's play.
//
// Every counter, in the words of the advice (n of d):
//   guard_band[b]   you were in Guard within 20 ticks after the opponent started an attack at range b (close / mid / far)
//   punished        hit runs that began while you were attacking (at most one per attack start) / your attack starts (lower = safer)
//   cont            after your hit landed (opponent health drop), you started another attack within 10 ticks / your hits landed
//   far_special     your far-range attack starts that are Specials / your far-range attack starts
//   air             ticks in the Air class / ticks with a known class
//   repeat          your attack starts that repeat your previous attack's class in the same band / your attack starts
//   pun_given       (added) the opponent's attack ended within 9 units without hitting you, and you hit it within 30 ticks after
//                   starting an attack within 20 / those openings
//   attack          (added) your attack starts / all your action starts (the Aggression share)
//   dmg_taken_spot[b][c]  health lost per hit run, by the range band and your class kBack ticks before the run began (as MatchLog)
//   dmg_taken, dmg_dealt, openings (hit runs on the opponent), ticks_band[b], toward / away (your own movement ticks)
//   wake-up (added, approximate until phase E maps knockdowns): after kDownTicks+ ticks in the Hit class, your first action within 20 ticks
//   (guard, attack, jump, move, or none = wait), and whether you were hit within 90 ticks
//   support (added): your L1 presses (the support call; the default layout), when the feed has your buttons
//   edge (added, finish()): hit runs and time near the edge of the area this match was fought in (outside the inner 70 % of the
//   2nd-98th percentile box of both fighters' positions), against the open middle
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "jsp_ghost_core.h"
#include "jsp_ghost_rec.h"

namespace jgs {

inline constexpr int kQuiet = 20, kBack = 8;          // jgt::MatchLog: a hit run starts after 20 quiet ticks; its spot is 8 ticks before
inline constexpr int kGuardWindow = 20;               // guard within 20 ticks of the opponent's attack start
inline constexpr int kContWindow = 10;                // attack again within 10 ticks of your hit
inline constexpr int kHitGap = 2;                     // health drops within 2 ticks of the previous one are the same hit
inline constexpr int kPunTry = 20, kPunLand = 30;     // punish: start an attack within 20 ticks, land within 30
inline constexpr int kPunRange = 2;                   // ... when the opponent's attack ended at D band 0-2 (under 9 units)
inline constexpr int kDownTicks = 45, kWakeChoice = 20, kWakeHit = 90;
inline constexpr int kSample = 6;                     // positions are sampled every 6 ticks for the edge test
inline constexpr size_t kMaxLines = 1000;             // ghost_stats.txt keeps the newest 1000 matches
inline constexpr uint16_t kBtnSq = 0x8000, kBtnTri = 0x1000, kBtnCir = 0x2000, kBtnX = 0x4000, kBtnR1 = 0x0800, kBtnR2 = 0x0200,
                          kBtnL1 = 0x0400, kBtnL2 = 0x0100;   // the recorder's pad bits (default layout)
inline constexpr uint16_t kSupportBtn = kBtnL1;      // ASSUMPTION: L1 calls the support (the default layout; the key map does not name it)
enum Wake : int { kWakeGuard = 0, kWakeAttack, kWakeJump, kWakeMove, kWakeWait, kWakeKinds };
// MatchLine.result: the same words as jgt::Panel.result
enum Result : int { kDrawOrUnknown = 0, kWin = 1, kLoss = 2 };

inline int band_of(int d) { return d <= 1 ? 0 : d <= 3 ? 1 : 2; }   // D (0-5) -> close, mid, far (jgt::band_of)
inline bool attacking(int c) { return c == jgh::kLight || c == jgh::kHeavy || c == jgh::kSpecial; }

struct Tick {
    uint8_t f[jgh::kFeats] = { 15, 15, 15, 15, 15, 15, 15, 15, 15 };   // the lookup features (only f[fD] is read here)
    int player_cls = jgh::kU, ghost_cls = jgh::kU;
    int32_t player_hp = 0, player_hp_max = 0, ghost_hp = 0, ghost_hp_max = 0;
    float px = 0, pz = 0, gx = 0, gz = 0;
    int ghost_family = 0;
    bool player_side_human = true;
    // added (defaults = unknown): the action ids (a new id in the same class is a new start, e.g. the next hit of a string) and the
    // player's fight buttons in the default layout (-1 unknown)
    int32_t player_act = -1, ghost_act = -1;
    int32_t player_buttons = -1;
};

struct Counter { uint32_t n = 0, d = 0; };

struct MatchStats {
    Counter guard_band[3], punished, cont, far_special, air, repeat;
    uint32_t dmg_taken_spot[3][16] = {}, dmg_taken = 0, dmg_dealt = 0, openings = 0;
    uint32_t ticks_band[3] = {}, toward = 0, away = 0;
    // added counters
    Counter pun_given, attack;
    uint32_t runs = 0, runs_spot[3][16] = {}, openings_band[3] = {}, longest = 0, hp_max = 0;
    uint32_t wake = 0, wake_choice[kWakeKinds] = {}, wake_hit = 0;
    uint32_t support = 0, input_ticks = 0, still = 0, ticks = 0;
    uint32_t edge_ok = 0, edge_dmg = 0, open_dmg = 0, edge_runs = 0, open_runs = 0, edge_ticks = 0, open_ticks = 0;

    void tick(const Tick& t);   // the same feed as jgt::MatchLog
    void finish();              // once, after the last tick: the edge split (idempotent; a parsed line is already finished)
    void merge(const MatchStats& o);
    void edge_split_();         // finish()'s edge test (internal)

    // streaming state (not saved)
    struct Snap { int8_t band = -1; uint8_t cls = jgh::kU; };
    struct RunPos { float x, z; uint32_t dmg; };
    Snap ring_[16]; int at_ = 0, nring_ = 0;
    bool prev_ = false, finished_ = false;
    int prev_pc_ = jgh::kU, prev_gc_ = jgh::kU; int32_t prev_pact_ = -1, prev_gact_ = -1, prev_btn_ = -1;
    int32_t last_php_ = 0, last_ghp_ = 0; float ppx_ = 0, ppz_ = 0, pgx_ = 0, pgz_ = 0;
    int quiet_p_ = 0, quiet_g_ = 0; bool in_p_ = false, in_g_ = false; int run_band_ = -1, run_doing_ = jgh::kU;
    bool gw_open_ = false; uint32_t gw_until_ = 0; int gw_band_ = 0;
    bool cont_open_ = false; uint32_t cont_until_ = 0; int64_t last_gdrop_ = -1000;
    bool gatt_ = false, gatt_hit_me_ = false, gatt_was_hit_ = false;
    bool pg_open_ = false, pg_tried_ = false; uint32_t pg_try_until_ = 0, pg_until_ = 0;
    int last_att_cls_ = -1, last_att_band_ = -9; uint32_t run_len_ = 0; bool att_open_ = false;
    uint32_t hit_len_ = 0; bool wake_open_ = false, wh_open_ = false; uint32_t wake_until_ = 0, wh_until_ = 0;
    std::vector<float> pos_;          // x, z pairs of both fighters (every kSample ticks)
    std::vector<float> mine_;         // the player's x, z (every kSample ticks)
    std::vector<RunPos> run_pos_;     // each hit run on the player: where it began, its damage
};

inline void MatchStats::tick(const Tick& t)
{
    using namespace jgh;
    const uint32_t T = ticks++;
    const int fd = t.f[fD];
    const int b = (fd > 5) ? -1 : band_of(fd);
    const int pc = t.player_cls & 15, gc = t.ghost_cls & 15;
    if (t.player_hp_max > 0 && (uint32_t)t.player_hp_max > hp_max) hp_max = (uint32_t)t.player_hp_max;
    if (b >= 0) ticks_band[b]++;
    if (pc != kU) { air.d++; if (pc == kAir) air.n++; }
    ring_[at_] = Snap{ (int8_t)b, (uint8_t)pc }; at_ = (at_ + 1) % 16; if (nring_ < 16) nring_++;
    if (T % kSample == 0) { pos_.push_back(t.px); pos_.push_back(t.pz); pos_.push_back(t.gx); pos_.push_back(t.gz); mine_.push_back(t.px); mine_.push_back(t.pz); }

    // windows that ran out
    if (gw_open_ && T > gw_until_) gw_open_ = false;
    if (cont_open_ && T > cont_until_) cont_open_ = false;
    if (pg_open_ && T > pg_until_) pg_open_ = false;
    if (wake_open_ && T > wake_until_) { wake_choice[kWakeWait]++; wake_open_ = false; }
    if (wh_open_ && T > wh_until_) wh_open_ = false;

    // the opponent: attack starts (the guard window) and ends (a punish opening)
    const bool g_new = prev_ && (t.ghost_act >= 0 && prev_gact_ >= 0 ? (t.ghost_act != prev_gact_ || gc != prev_gc_) : gc != prev_gc_);
    if (g_new && attacking(gc) && b >= 0) { guard_band[b].d++; gw_open_ = true; gw_until_ = T + kGuardWindow; gw_band_ = b; }
    if (attacking(gc)) { if (!gatt_) { gatt_ = true; gatt_hit_me_ = false; gatt_was_hit_ = false; } }
    else if (gatt_) {
        if (gc != kHit && gc != kU && !gatt_hit_me_ && !gatt_was_hit_ && fd <= kPunRange) {
            pun_given.d++; pg_open_ = true; pg_tried_ = false; pg_try_until_ = T + kPunTry; pg_until_ = T + kPunLand;
        }
        gatt_ = false;
    }

    // getting up (approximate): a long Hit run ended
    if (pc == kHit) hit_len_++;
    else {
        if (hit_len_ >= (uint32_t)kDownTicks && pc != kU) { wake++; wake_open_ = true; wake_until_ = T + kWakeChoice; wh_open_ = true; wh_until_ = T + kWakeHit; }
        hit_len_ = 0;
    }

    // the player's action starts
    const bool p_new = prev_ && (t.player_act >= 0 && prev_pact_ >= 0 ? (t.player_act != prev_pact_ || pc != prev_pc_) : pc != prev_pc_);
    if (p_new && pc != kU && pc != kNeutral && pc != kHit) {
        attack.d++;
        if (wake_open_) {
            wake_choice[pc == kGuard ? kWakeGuard : attacking(pc) ? kWakeAttack : pc == kAir ? kWakeJump : kWakeMove]++;
            wake_open_ = false;
        }
        if (attacking(pc)) {
            attack.n++; punished.d++; att_open_ = true;
            if (b == 2) { far_special.d++; if (pc == kSpecial) far_special.n++; }
            repeat.d++;
            if (pc == last_att_cls_ && b == last_att_band_) { repeat.n++; run_len_++; } else run_len_ = 1;
            if (run_len_ > longest) longest = run_len_;
            last_att_cls_ = pc; last_att_band_ = b;
            if (cont_open_) { cont.n++; cont_open_ = false; }
            if (pg_open_ && T <= pg_try_until_) pg_tried_ = true;
        }
    }
    if (gw_open_ && pc == kGuard) { guard_band[gw_band_].n++; gw_open_ = false; }

    // hit runs on the player (jgt::MatchLog's rule)
    if (prev_ && t.player_hp < last_php_) {
        const uint32_t dmg = (uint32_t)(last_php_ - t.player_hp);
        if (quiet_p_ >= kQuiet || !in_p_) {
            const Snap s = nring_ > kBack ? ring_[(at_ + 16 - 1 - kBack) % 16] : ring_[(at_ + 16 - nring_) % 16];
            run_band_ = s.band; run_doing_ = s.cls; in_p_ = true; runs++;
            if (attacking(s.cls) && att_open_) { punished.n++; att_open_ = false; }   // at most one per attack start (n <= d)
            if (run_band_ >= 0) runs_spot[run_band_][run_doing_ & 15]++;
            run_pos_.push_back(RunPos{ t.px, t.pz, 0 });
        }
        if (run_band_ >= 0) dmg_taken_spot[run_band_][run_doing_ & 15] += dmg;
        dmg_taken += dmg;
        if (!run_pos_.empty()) run_pos_.back().dmg += dmg;
        quiet_p_ = 0;
        if (gatt_) gatt_hit_me_ = true;
        if (wh_open_) { wake_hit++; wh_open_ = false; }
    } else if (in_p_ && ++quiet_p_ >= kQuiet) in_p_ = false;
    if (prev_ && t.player_hp > last_php_) in_p_ = false;   // a refill ends a run

    // hit runs on the opponent
    if (prev_ && t.ghost_hp < last_ghp_) {
        dmg_dealt += (uint32_t)(last_ghp_ - t.ghost_hp);
        if (quiet_g_ >= kQuiet || !in_g_) { openings++; if (b >= 0) openings_band[b]++; in_g_ = true; }
        quiet_g_ = 0;
        if ((int64_t)T - last_gdrop_ > kHitGap) { cont.d++; cont_open_ = true; cont_until_ = T + kContWindow; }
        last_gdrop_ = T;
        if (pg_open_ && pg_tried_) { pun_given.n++; pg_open_ = false; }
        if (gatt_) gatt_was_hit_ = true;
    } else if (in_g_ && ++quiet_g_ >= kQuiet) in_g_ = false;
    if (prev_ && t.ghost_hp > last_ghp_) in_g_ = false;

    // your own movement: toward / away from where the opponent was
    if (prev_ && pc != kHit) {
        const double vx = (double)t.px - ppx_, vz = (double)t.pz - ppz_, v2 = vx * vx + vz * vz;
        if (v2 > 0.0025 && v2 < 25.0) {
            const double ux = (double)pgx_ - ppx_, uz = (double)pgz_ - ppz_, l = std::sqrt(ux * ux + uz * uz);
            if (l > 1e-3) {
                const double m = (vx * ux + vz * uz) / l, v = std::sqrt(v2);
                if (m > 0.5 * v) toward++; else if (m < -0.5 * v) away++;
            }
        } else if (v2 <= 0.0025 && pc == kNeutral) still++;
    }

    // the support call
    if (t.player_buttons >= 0) {
        input_ticks++;
        if (prev_btn_ >= 0 && (t.player_buttons & kSupportBtn) && !(prev_btn_ & kSupportBtn)) support++;
    }

    prev_ = true; prev_pc_ = pc; prev_gc_ = gc; prev_pact_ = t.player_act; prev_gact_ = t.ghost_act; prev_btn_ = t.player_buttons;
    last_php_ = t.player_hp; last_ghp_ = t.ghost_hp; ppx_ = t.px; ppz_ = t.pz; pgx_ = t.gx; pgz_ = t.gz;
}

// the p-th percentile (0-100) of v by the floor index rule (ghost_stats.py does the same)
inline double pctile(std::vector<double>& v, int p) { std::sort(v.begin(), v.end()); return v[(v.size() - 1) * (size_t)p / 100]; }

inline void MatchStats::finish()
{
    if (finished_) return;
    finished_ = true;
    if (wake_open_) { wake_choice[kWakeWait]++; wake_open_ = false; }
    edge_split_();
    // review L1-1: the position buffers are only needed for the split; a kept MatchLine must not hold them
    std::vector<float>().swap(pos_); std::vector<float>().swap(mine_); std::vector<RunPos>().swap(run_pos_);
}

inline void MatchStats::edge_split_()
{
    const size_t n = pos_.size() / 2;
    if (n < 100) return;
    std::vector<double> xs, zs;
    for (size_t i = 0; i < n; i++) { xs.push_back(pos_[2 * i]); zs.push_back(pos_[2 * i + 1]); }
    const double x0 = pctile(xs, 2), x1 = pctile(xs, 98), z0 = pctile(zs, 2), z1 = pctile(zs, 98);
    const double wx = x1 - x0, wz = z1 - z0;
    if (!(wx >= 5.0) || !(wz >= 5.0)) return;
    const double ix0 = x0 + 0.15 * wx, ix1 = x1 - 0.15 * wx, iz0 = z0 + 0.15 * wz, iz1 = z1 - 0.15 * wz;
    auto edge = [&](double x, double z) { return x < ix0 || x > ix1 || z < iz0 || z > iz1; };
    edge_ok = 1;
    for (size_t i = 0; i + 1 < mine_.size(); i += 2) { if (edge(mine_[i], mine_[i + 1])) edge_ticks += kSample; else open_ticks += kSample; }
    for (const RunPos& r : run_pos_) { if (edge(r.x, r.z)) { edge_dmg += r.dmg; edge_runs++; } else { open_dmg += r.dmg; open_runs++; } }
}

inline void add(Counter& a, const Counter& b) { a.n += b.n; a.d += b.d; }
inline void MatchStats::merge(const MatchStats& o)
{
    for (int b = 0; b < 3; b++) {
        add(guard_band[b], o.guard_band[b]); ticks_band[b] += o.ticks_band[b]; openings_band[b] += o.openings_band[b];
        for (int c = 0; c < 16; c++) { dmg_taken_spot[b][c] += o.dmg_taken_spot[b][c]; runs_spot[b][c] += o.runs_spot[b][c]; }
    }
    add(punished, o.punished); add(cont, o.cont); add(far_special, o.far_special); add(air, o.air); add(repeat, o.repeat);
    add(pun_given, o.pun_given); add(attack, o.attack);
    dmg_taken += o.dmg_taken; dmg_dealt += o.dmg_dealt; openings += o.openings; toward += o.toward; away += o.away;
    runs += o.runs; longest = std::max(longest, o.longest); hp_max = std::max(hp_max, o.hp_max);
    wake += o.wake; for (int k = 0; k < kWakeKinds; k++) wake_choice[k] += o.wake_choice[k]; wake_hit += o.wake_hit;
    support += o.support; input_ticks += o.input_ticks; still += o.still; ticks += o.ticks;
    edge_ok += o.edge_ok; edge_dmg += o.edge_dmg; open_dmg += o.open_dmg; edge_runs += o.edge_runs; open_runs += o.open_runs;
    edge_ticks += o.edge_ticks; open_ticks += o.open_ticks;
}

// ---- the stats file ---------------------------------------------------------------------------------------------------------------------
// "# jgstats 1", then one line per match: day \t char \t opp \t level \t result \t score \t key=n/d or key=n ... (tab separated; spaces
// are accepted on read). day = YYYYMMDD. level 1-4 for a ghost match, 0 for a recording. Unknown keys are kept on their line; comment
// lines are kept; malformed lines are dropped (counted in `dropped`).
struct MatchLine {
    uint32_t day = 0; int character = -1, opponent = -1, level = 0, result = kDrawOrUnknown; double score = 0; std::string source = "ghost";
    MatchStats s;
    std::vector<std::string> other_keys;   // added: unknown key=value tokens, kept as they were
};

// score = result (win 1, draw 0.5, loss 0) + 0.5 x (dealt - taken) / max HP, rounded to thousandths (both tools round the same way)
inline double score_of(int result, uint32_t dealt, uint32_t taken, uint32_t hp_max)
{
    const double r = result == kWin ? 1.0 : result == kLoss ? 0.0 : 0.5;
    const double d = hp_max ? 0.5 * ((double)dealt - (double)taken) / (double)hp_max : 0.0;
    return std::floor((r + d) * 1000.0 + 0.5) / 1000.0;
}

namespace detail {
struct Field { const char* key; Counter* (*c)(MatchStats&); uint32_t* (*u)(MatchStats&); };   // a Counter (n/d) or a uint32
#define JGS_C(k, m) Field{ k, [](MatchStats& s) { return &s.m; }, nullptr }
#define JGS_U(k, m) Field{ k, nullptr, [](MatchStats& s) { return &s.m; } }
inline const std::vector<Field>& fields()
{
    static const std::vector<Field> f = {
        JGS_C("guard_close", guard_band[0]), JGS_C("guard_mid", guard_band[1]), JGS_C("guard_far", guard_band[2]),
        JGS_C("punished", punished), JGS_C("cont", cont), JGS_C("far_special", far_special), JGS_C("air", air), JGS_C("repeat", repeat),
        JGS_C("pun_given", pun_given), JGS_C("attack", attack),
        JGS_U("dmg_taken", dmg_taken), JGS_U("dmg_dealt", dmg_dealt), JGS_U("openings", openings),
        JGS_U("ticks_close", ticks_band[0]), JGS_U("ticks_mid", ticks_band[1]), JGS_U("ticks_far", ticks_band[2]),
        JGS_U("toward", toward), JGS_U("away", away),
        JGS_U("open_close", openings_band[0]), JGS_U("open_mid", openings_band[1]), JGS_U("open_far", openings_band[2]),
        JGS_U("runs", runs), JGS_U("longest", longest), JGS_U("hp_max", hp_max),
        JGS_U("wake", wake), JGS_U("wake_guard", wake_choice[0]), JGS_U("wake_attack", wake_choice[1]), JGS_U("wake_jump", wake_choice[2]),
        JGS_U("wake_move", wake_choice[3]), JGS_U("wake_wait", wake_choice[4]), JGS_U("wake_hit", wake_hit),
        JGS_U("support", support), JGS_U("input_ticks", input_ticks), JGS_U("still", still), JGS_U("ticks", ticks),
        JGS_U("edge_ok", edge_ok), JGS_U("edge_dmg", edge_dmg), JGS_U("open_dmg", open_dmg), JGS_U("edge_runs", edge_runs),
        JGS_U("open_runs", open_runs), JGS_U("edge_ticks", edge_ticks), JGS_U("open_ticks", open_ticks),
    };
    return f;
}
#undef JGS_C
#undef JGS_U
inline bool num(const std::string& s, uint32_t* v)
{
    if (s.empty() || s.size() > 10) return false;
    uint64_t x = 0;
    for (char c : s) { if (c < '0' || c > '9') return false; x = x * 10 + (uint64_t)(c - '0'); }
    if (x > 0xFFFFFFFFull) return false;
    *v = (uint32_t)x; return true;
}
inline bool inum(const std::string& s, int lo, int hi, int* v)
{
    if (s.empty() || s.size() > 9) return false;
    size_t i = 0; bool neg = false;
    if (s[0] == '-') { neg = true; i = 1; if (s.size() == 1) return false; }
    long x = 0;
    for (; i < s.size(); i++) { if (s[i] < '0' || s[i] > '9') return false; x = x * 10 + (s[i] - '0'); }
    if (neg) x = -x;
    if (x < lo || x > hi) return false;
    *v = (int)x; return true;
}
inline bool key_ok(const std::string& k)
{
    if (k.empty() || k.size() > 40) return false;
    for (char c : k) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.')) return false;
    return true;
}
}  // namespace detail

inline std::string score_text(double s)
{
    const long long m = (long long)std::floor(s * 1000.0 + 0.5);
    char b[32]; std::snprintf(b, sizeof b, "%s%lld.%03lld", m < 0 ? "-" : "", (m < 0 ? -m : m) / 1000, (m < 0 ? -m : m) % 1000);
    return b;
}

inline std::string save_line(const MatchLine& l)
{
    char b[96];
    std::snprintf(b, sizeof b, "%u\t%d\t%d\t%d\t%d\t", l.day, l.character, l.opponent, l.level, l.result);
    std::string s = b + score_text(l.score);
    s += "\tsrc=" + l.source;
    MatchStats& ms = const_cast<MatchStats&>(l.s);   // the accessors only read here
    for (const detail::Field& f : detail::fields()) {
        if (f.c) { const Counter* c = f.c(ms); std::snprintf(b, sizeof b, "\t%s=%u/%u", f.key, c->n, c->d); }
        else { const uint32_t* u = f.u(ms); if (!*u) continue; std::snprintf(b, sizeof b, "\t%s=%u", f.key, *u); }
        s += b;
    }
    for (int bd = 0; bd < 3; bd++) for (int c = 0; c < 16; c++) {
        if (l.s.dmg_taken_spot[bd][c]) { std::snprintf(b, sizeof b, "\tspot_%d_%d=%u", bd, c, l.s.dmg_taken_spot[bd][c]); s += b; }
        if (l.s.runs_spot[bd][c]) { std::snprintf(b, sizeof b, "\trspot_%d_%d=%u", bd, c, l.s.runs_spot[bd][c]); s += b; }
    }
    for (const std::string& o : l.other_keys) s += "\t" + o;
    return s;
}

// one data line -> *l (false: malformed, nothing kept)
inline bool parse_line(const std::string& line, MatchLine* out)
{
    std::vector<std::string> tok; std::string cur;
    for (char c : line) {
        if (c == '\t' || c == ' ') { if (!cur.empty()) tok.push_back(cur); cur.clear(); }
        else if (c == '\r' || c == '\n') {}
        else if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7E) return false;
        else cur += c;
    }
    if (!cur.empty()) tok.push_back(cur);
    if (tok.size() < 6 || tok.size() > 400) return false;
    MatchLine l;
    uint32_t day = 0;
    if (!detail::num(tok[0], &day) || day > 99991231u) return false;
    l.day = day;
    if (!detail::inum(tok[1], -1, 999, &l.character) || !detail::inum(tok[2], -1, 999, &l.opponent) || !detail::inum(tok[3], 0, 4, &l.level)
        || !detail::inum(tok[4], 0, 2, &l.result)) return false;
    { char* e = nullptr; const double sc = std::strtod(tok[5].c_str(), &e); if (!e || *e || !(sc == sc) || sc < -100 || sc > 100) return false; l.score = sc; }
    std::vector<std::string> seen;
    for (size_t i = 6; i < tok.size(); i++) {
        const std::string& t = tok[i];
        const size_t eq = t.find('=');
        if (eq == std::string::npos || eq == 0) return false;
        const std::string k = t.substr(0, eq), v = t.substr(eq + 1);
        if (!detail::key_ok(k)) return false;
        if (std::find(seen.begin(), seen.end(), k) != seen.end()) return false;
        seen.push_back(k);
        if (k == "src") {
            if (v.empty() || v.size() > 16) return false;
            for (char c : v) if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return false;
            l.source = v; continue;
        }
        bool known = false;
        for (const detail::Field& f : detail::fields()) {
            if (k != f.key) continue;
            known = true;
            if (f.c) {
                const size_t sl = v.find('/');
                Counter c;
                if (sl == std::string::npos || !detail::num(v.substr(0, sl), &c.n) || !detail::num(v.substr(sl + 1), &c.d) || c.n > c.d) return false;
                *f.c(l.s) = c;
            } else {
                uint32_t u = 0; if (!detail::num(v, &u)) return false;
                *f.u(l.s) = u;
            }
        }
        if (known) continue;
        int bd = -1, c = -1;
        const bool sp = k.rfind("spot_", 0) == 0, rs = k.rfind("rspot_", 0) == 0;
        if (sp || rs) {
            const std::string rest = k.substr(sp ? 5 : 6);
            const size_t us = rest.find('_');
            uint32_t u = 0;
            if (us == std::string::npos || !detail::inum(rest.substr(0, us), 0, 2, &bd) || !detail::inum(rest.substr(us + 1), 0, 15, &c) || !detail::num(v, &u)) return false;
            (sp ? l.s.dmg_taken_spot : l.s.runs_spot)[bd][c] = u;
            continue;
        }
        if (v.size() > 40) return false;
        l.other_keys.push_back(t);
    }
    l.s.finished_ = true;
    *out = std::move(l);
    return true;
}

struct StatsFile {
    std::vector<MatchLine> lines;
    std::vector<std::string> other;   // comment lines (kept on save)
    uint32_t dropped = 0;             // added: malformed lines dropped by the last parse
    // false: a newer file version (leave the file alone); an empty text is a valid empty file
    bool parse(const std::string& text)
    {
        lines.clear(); other.clear(); dropped = 0;
        size_t i = 0; bool first = true;
        while (i < text.size()) {
            size_t e = text.find('\n', i); if (e == std::string::npos) e = text.size();
            std::string ln = text.substr(i, e - i); i = e + 1;
            while (!ln.empty() && (ln.back() == '\r' || ln.back() == ' ')) ln.pop_back();
            if (ln.empty()) continue;
            if (first) {
                first = false;
                if (ln.rfind("# jgstats ", 0) == 0) { int v = 0; if (!detail::inum(ln.substr(10), 0, 999, &v) || v != 1) return false; continue; }
            }
            if (ln[0] == '#') { if (ln.size() <= 200) other.push_back(ln); continue; }
            MatchLine l;
            if (ln.size() <= 8192 && parse_line(ln, &l)) lines.push_back(std::move(l)); else dropped++;
        }
        if (lines.size() > kMaxLines) lines.erase(lines.begin(), lines.begin() + (lines.size() - kMaxLines));
        return true;
    }
    std::string save() const
    {
        std::string s = "# jgstats 1\n";
        for (const std::string& o : other) s += o + "\n";
        for (const MatchLine& l : lines) s += save_line(l) + "\n";
        return s;
    }
    void add(const MatchLine& l)
    {
        lines.push_back(l);
        lines.back().s.finish();
        if (lines.size() > kMaxLines) lines.erase(lines.begin(), lines.begin() + (lines.size() - kMaxLines));
    }
    void clear() { lines.clear(); other.clear(); dropped = 0; }   // "Delete my recordings" clears the counts too (13.R.2)
};

// ---- class maps: which class an action id is -----------------------------------------------------------------------------------------
// From a ghost (its MOVE section, for the ghost's character) or a movemap text ("act,class" lines, '#' comments). An action without a
// class falls back to the fighter's inputs when they are known (below), else jgh::kU.
struct ClassMap {
    std::map<int, std::map<int32_t, uint8_t>> by_char;
    std::map<int32_t, uint8_t> any;    // for every character
    int get(int ch, int32_t act) const
    {
        const auto c = by_char.find(ch);
        if (c != by_char.end()) { const auto a = c->second.find(act); if (a != c->second.end()) return a->second; }
        const auto a = any.find(act);
        return a != any.end() ? a->second : jgh::kU;
    }
    bool empty() const { return by_char.empty() && any.empty(); }
};
inline void add_ghost(const jgh::Ghost& g, ClassMap* m)
{
    auto& t = m->by_char[g.character];
    for (const auto& e : g.move) if (e.second <= jgh::kHit) t[(int32_t)e.first] = e.second;
}
// "act,class" per line; ch < 0 = any character. false (and nothing added) on a malformed line
inline bool add_movemap(const std::string& text, int ch, ClassMap* m, std::string* why = nullptr)
{
    std::map<int32_t, uint8_t> add;
    size_t i = 0; int line = 0;
    while (i < text.size()) {
        size_t e = text.find('\n', i); if (e == std::string::npos) e = text.size();
        std::string ln = text.substr(i, e - i); i = e + 1; line++;
        while (!ln.empty() && (ln.back() == '\r' || ln.back() == ' ')) ln.pop_back();
        if (ln.empty() || ln[0] == '#') continue;
        const size_t c = ln.find(',');
        int a = 0, k = 0;
        if (c == std::string::npos || !detail::inum(ln.substr(0, c), 0, 99999999, &a) || !detail::inum(ln.substr(c + 1), 0, jgh::kHit, &k)) {
            if (why) *why = "movemap line " + std::to_string(line);
            return false;
        }
        add[a] = (uint8_t)k;
    }
    auto& t = ch < 0 ? m->any : m->by_char[ch];
    for (auto& kv : add) t[kv.first] = kv.second;
    return true;
}

// ---- recordings ------------------------------------------------------------------------------------------------------------------------
inline constexpr size_t kMaxRecBytes = 64u << 20;
inline constexpr size_t kMaxRows = 216000;   // two hours of fight ticks
inline constexpr size_t kMinRows = 60;
struct Recording {
    int format = 0, local = 0, stage = -1;
    uint32_t day = 0;
    int chars[jgr::kFighters] = { -1, -1, -1, -1 }, ctl[jgr::kFighters] = { -1, -1, -1, -1 }, team[jgr::kFighters] = { -1, -1, -1, -1 };
    bool online = false;
    std::vector<jgr::Row> rows;
    uint32_t bad_rows = 0;   // malformed rows skipped
    int team_of(int k) const { return team[k] >= 0 ? team[k] : (k < 2 ? 0 : 1); }
};

namespace detail {
inline bool sane(jgr::Fighter& f)
{
    const float v[4] = { f.x, f.y, f.z, f.yaw };
    for (float x : v) if (!(x == x) || x > 1e5f || x < -1e5f) return false;
    if (f.hp < 0 || f.hp_max <= 0 || f.hp > f.hp_max) return false;
    return true;
}
}  // namespace detail

// false (and *why) for anything that is not a usable recording of the local player's own play
inline bool parse_recording(const char* d, size_t n, Recording* out, std::string* why)
{
    auto no = [&](const char* w) { if (why) *why = w; return false; };
    if (!d || n == 0) return no("empty");
    if (n > kMaxRecBytes) return no("file too large");
    Recording r;
    bool cols = false, side_opp = false, head = false;
    size_t i = 0;
    while (i < n) {
        size_t e = i; while (e < n && d[e] != '\n') e++;
        const size_t len = e - i;
        if (len > 4096) { if (cols) r.bad_rows++; i = e + 1; continue; }
        std::string ln(d + i, len); i = e + 1;
        while (!ln.empty() && ln.back() == '\r') ln.pop_back();
        if (ln.empty()) continue;
        if (ln.find('\0') != std::string::npos) { if (cols) r.bad_rows++; continue; }
        if (ln[0] == '#') {
            if (cols) continue;
            int v = 0;
            if (ln.rfind("# jsp ghost recording, format ", 0) == 0) { if (!detail::inum(ln.substr(30), 1, 99, &r.format)) return no("format line"); head = true; }
            else if (ln.rfind("# date ", 0) == 0) { const std::string s = ln.substr(7, 8); uint32_t dd = 0; if (detail::num(s, &dd) && dd >= 20000101u && dd <= 99991231u) r.day = dd; }
            else if (ln.rfind("# stage ", 0) == 0) { if (detail::inum(ln.substr(8), -1, 9999, &v)) r.stage = v; }
            else if (ln.rfind("# local_slot ", 0) == 0) { if (!detail::inum(ln.substr(13), 0, 3, &r.local)) return no("local slot"); }
            else if (ln.rfind("# slots char/ctl/team:", 0) == 0) {
                const std::string s = ln.substr(22);
                int k = 0; size_t p = 0;
                while (k < jgr::kFighters && p < s.size()) {
                    while (p < s.size() && s[p] == ' ') p++;
                    size_t q = p; while (q < s.size() && s[q] != ' ') q++;
                    const std::string t = s.substr(p, q - p); p = q;
                    if (t.empty()) break;
                    const size_t a = t.find('/'), b = a == std::string::npos ? a : t.find('/', a + 1);
                    if (b == std::string::npos) return no("slots line");
                    int c0 = 0, c1 = 0, c2 = 0;
                    if (!detail::inum(t.substr(0, a), -1, 999, &c0) || !detail::inum(t.substr(a + 1, b - a - 1), -1, 9, &c1) || !detail::inum(t.substr(b + 1), -1, 9, &c2)) return no("slots line");
                    r.chars[k] = c0; r.ctl[k] = c1; r.team[k] = c2; k++;
                }
            }
            else if (ln == "# online 1") r.online = true;
            else if (ln == "# side opponent") side_opp = true;
            // every other '#' line (the player tags among them) is not read
            continue;
        }
        if (ln.rfind("tick,", 0) == 0) { if (cols) r.bad_rows++; cols = true; continue; }
        if (!cols) continue;
        if (r.rows.size() >= kMaxRows) return no("too long");
        jgr::Row row;
        if (!jgr::parse_row(ln.c_str(), &row)) { r.bad_rows++; continue; }
        for (auto& f : row.f) if (f.ok && !detail::sane(f)) f.ok = false;
        r.rows.push_back(row);
    }
    if (!head || !cols) return no("not a ghost recording");
    if (side_opp) return no("the other player's side");
    if (r.chars[r.local] < 0) return no("no local fighter");
    if (r.rows.size() < kMinRows) return no("too short");
    // the builder's trim: the match can end with the HUD still up; cut 30 ticks after the last change of any fighter
    size_t last = 0;
    for (size_t t = 1; t < r.rows.size(); t++)
        for (int k = 0; k < jgr::kFighters; k++) {
            const jgr::Fighter &a = r.rows[t].f[k], &b = r.rows[t - 1].f[k];
            if (a.x != b.x || a.z != b.z || a.act != b.act || a.hp != b.hp) { last = t; break; }
        }
    if (last + 30 < r.rows.size()) r.rows.resize(last + 30);
    *out = std::move(r);
    return true;
}

// the default layout's fight buttons from a mapped action word (ghost_build.py aw_buttons)
inline uint16_t aw_buttons(int64_t w)
{
    static const struct { int bit; uint16_t m; } k[] = { { 4, kBtnSq }, { 13, kBtnSq }, { 5, kBtnTri }, { 15, kBtnTri }, { 6, kBtnCir }, { 17, kBtnCir },
        { 7, kBtnX }, { 8, kBtnR1 }, { 9, kBtnR2 }, { 10, kBtnL2 }, { 12, kBtnL1 }, { 14, kBtnR1 | kBtnSq }, { 16, kBtnR1 | kBtnTri },
        { 19, kBtnR1 | kBtnCir }, { 22, kBtnR1 | kBtnX }, { 23, 0x0002 }, { 11, 0x0004 }, { 24, 0x0004 } };
    uint16_t b = 0;
    for (const auto& e : k) if ((w >> e.bit) & 1) b |= e.m;
    if ((w >> 18) & 1) b |= kBtnCir;
    return b & jgh::kFightButtons;
}

// A fighter's class from its inputs, when the class map has no answer (approximate): an attack press is that attack for 15 ticks
// (with R1 / L1 / L2 held: Special), Cross a jump for 20, R2 / L2 a move for 10, R1 held a guard; a health drop is Hit for 20 ticks.
struct InputClass {
    int cls = jgh::kNeutral, left = 0; int32_t seq = 0, prev = -1;
    // -> the class; *act = a new id for every new action (so a string's next press is a new start)
    int step(int32_t buttons, bool hit, int32_t* act)
    {
        using namespace jgh;
        const int32_t nb = prev >= 0 ? (buttons & ~prev) : 0;
        prev = buttons;
        if (hit) { if (cls != kHit) seq++; cls = kHit; left = 20; }
        else if (nb & (kBtnSq | kBtnTri | kBtnCir)) {
            cls = (buttons & (kBtnR1 | kBtnL1 | kBtnL2)) ? kSpecial : (nb & kBtnSq) ? kLight : (nb & kBtnTri) ? kHeavy : kSpecial;
            left = 15; seq++;
        }
        else if (nb & kBtnX) { cls = kAir; left = 20; seq++; }
        else if (nb & (kBtnR2 | kBtnL2)) { cls = kMove; left = 10; seq++; }
        else if (buttons & kBtnR1) { if (cls != kGuard) seq++; cls = kGuard; left = 0; }
        else if (left > 0) left--;
        else { if (cls != kNeutral) seq++; cls = kNeutral; }
        *act = seq;
        return cls;
    }
};

// The band index 0..5 of a ground distance (jgh::Band defaults; the same edges as the situation key)
inline int dist_band(double d)
{
    static const double e[5] = { 2.5, 5.0, 9.0, 15.0, 25.0 };
    int k = 0; while (k < 5 && d >= e[k]) k++;
    return k;
}

struct RecInfo2 { int player = 0, opponent = -1, my_char = -1, opp_char = -1; uint32_t ticks = 0; };
// The Ticks of a recording: the player = the local slot, the "ghost" = the opposing fighter that is nearest most often (lowest slot on
// a tie). Ticks where either is unreadable are left out. *info: who was who.
inline std::vector<Tick> recording_ticks(const Recording& r, const ClassMap& m, RecInfo2* info = nullptr)
{
    std::vector<Tick> out;
    const int k = r.local;
    uint32_t near[jgr::kFighters] = {};
    for (const jgr::Row& row : r.rows) {
        const jgr::Fighter& me = row.f[k];
        if (!me.ok) continue;
        int best = -1; double bd = 1e300;
        for (int j = 0; j < jgr::kFighters; j++) {
            if (r.team_of(j) == r.team_of(k) || !row.f[j].ok || row.f[j].hp <= 0) continue;
            const double dx = (double)row.f[j].x - me.x, dz = (double)row.f[j].z - me.z, d2 = dx * dx + dz * dz;
            if (d2 < bd) { bd = d2; best = j; }
        }
        if (best >= 0) near[best]++;
    }
    int o = -1; uint32_t on = 0;
    for (int j = 0; j < jgr::kFighters; j++) if (near[j] > on) { on = near[j]; o = j; }
    if (info) { info->player = k; info->opponent = o; info->my_char = r.chars[k]; info->opp_char = o >= 0 ? r.chars[o] : -1; }
    if (o < 0) return out;
    InputClass ip, io;
    int32_t php = -1, ohp = -1;
    for (const jgr::Row& row : r.rows) {
        const jgr::Fighter &me = row.f[k], &op = row.f[o];
        // inputs: the local pad (format 2+: through the action word, so a custom layout reads as the default one); the opponent's action word
        const int32_t pb = me.aw >= 0 ? (int32_t)aw_buttons(me.aw) : (int32_t)(row.pad.buttons & jgh::kFightButtons);
        const int32_t ob = op.aw >= 0 ? (int32_t)aw_buttons(op.aw) : -1;
        if (!me.ok || !op.ok) continue;
        const bool p_hit = php >= 0 && me.hp < php, o_hit = ohp >= 0 && op.hp < ohp;
        php = me.hp; ohp = op.hp;
        Tick t;
        const double dx = (double)op.x - me.x, dz = (double)op.z - me.z;
        t.f[jgh::fD] = (uint8_t)dist_band(std::sqrt(dx * dx + dz * dz));
        int32_t pa = -1, oa = -1;
        const int pcm = me.act >= 0 ? m.get(r.chars[k], me.act) : jgh::kU;
        const int pci = ip.step(pb, p_hit, &pa);
        if (pcm != jgh::kU) { t.player_cls = pcm; t.player_act = me.act; } else { t.player_cls = pci; t.player_act = pa; }
        const int ocm = op.act >= 0 ? m.get(r.chars[o], op.act) : jgh::kU;
        int oci = jgh::kU;
        if (ob >= 0) oci = io.step(ob, o_hit, &oa);
        if (ocm != jgh::kU) { t.ghost_cls = ocm; t.ghost_act = op.act; } else { t.ghost_cls = oci; t.ghost_act = ob >= 0 ? oa : -1; }
        t.f[jgh::fS] = (uint8_t)(t.ghost_cls & 15); t.f[jgh::fO] = (uint8_t)(t.player_cls & 15);
        t.player_hp = me.hp; t.player_hp_max = me.hp_max; t.ghost_hp = op.hp; t.ghost_hp_max = op.hp_max;
        t.px = me.x; t.pz = me.z; t.gx = op.x; t.gz = op.z;
        t.player_buttons = pb;
        t.player_side_human = r.ctl[k] != 2;
        out.push_back(t);
    }
    if (info) info->ticks = (uint32_t)out.size();
    return out;
}

// The result of a recording from the last readable row: a side with no health left lost; otherwise the larger remaining team health
// share (by over 5 points) won; else a draw. (Approximate: a ghost match line carries the game's own result.)
inline int recording_result(const Recording& r)
{
    double mine = 0, theirs = 0; int nm = 0, nt = 0;
    for (size_t i = r.rows.size(); i-- > 0;) {
        const jgr::Row& row = r.rows[i];
        bool any = false;
        for (int j = 0; j < jgr::kFighters; j++) if (row.f[j].ok) any = true;
        if (!any) continue;
        for (int j = 0; j < jgr::kFighters; j++) {
            if (!row.f[j].ok || r.chars[j] < 0) continue;
            const double s = (double)row.f[j].hp / row.f[j].hp_max;
            if (r.team_of(j) == r.team_of(r.local)) { mine += s; nm++; } else { theirs += s; nt++; }
        }
        break;
    }
    if (!nm || !nt) return kDrawOrUnknown;
    mine /= nm; theirs /= nt;
    if (theirs <= 0 && mine > 0) return kWin;
    if (mine <= 0 && theirs > 0) return kLoss;
    return mine > theirs + 0.05 ? kWin : theirs > mine + 0.05 ? kLoss : kDrawOrUnknown;
}

// One recording -> one stats line (source "rec", level 0). false when the recording has no opponent.
inline bool line_from_recording(const Recording& r, const ClassMap& m, MatchLine* out)
{
    RecInfo2 info;
    const std::vector<Tick> ts = recording_ticks(r, m, &info);
    if (ts.empty()) return false;
    MatchLine l;
    for (const Tick& t : ts) l.s.tick(t);
    l.s.finish();
    l.day = r.day; l.character = info.my_char; l.opponent = info.opp_char; l.level = 0; l.source = "rec";
    l.result = recording_result(r);
    l.score = score_of(l.result, l.s.dmg_dealt, l.s.dmg_taken, l.s.hp_max);
    *out = std::move(l);
    return true;
}

}  // namespace jgs
