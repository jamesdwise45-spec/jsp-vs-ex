/* ENHANCEMENT (offline only; nothing happens until the player turns it on): Ghost Training GT0. A ghost (a .jghost file built from a
 * player's recordings, jsp_ghost.cpp / jsp_ghost_core.h) is the Training opponent, in a STANDARD MATCH (the owner 2026-11-29: "when you
 * turn ghost mode on you have to play it like a standard match, there wont be a lab rules option").
 *
 * Where the player meets it (inside Training only, the owner's answer: no new main-menu line):
 *   - Character Select (Training, 1 Player): on the opponent's COM Level row, Right past 5 stars gives "Ghost" (the game's own stars with a
 *     blue tint, jsp_game.cpp ghost_charsel / ghost_tint_rects); Stage Select then keeps the game's 300 s timer (locked) instead of
 *     Training's Unlimited, and the fight is a ghost match.
 *   - The Training pause menu (feat_training_menu.cpp, the GHOST EXTENSION POINT): a "Ghost" category. In practice: Ghost (the installed
 *     ghosts of the opponent's fighter), Level, Start Ghost Match, Record my fights. Start Ghost Match restarts the fight at once as a
 *     standard match (the game's own Restart and its Yes / No; same fighters and stage). In a ghost match: Ghost, Level (a change asks to
 *     restart the match at that level), Record my fights, Back to Training; "What would they do?" (the ghost table's top 3 replies, entered
 *     on purpose); "This Match" (the tester numbers and the session's wins and losses). The practice categories are not shown in a match.
 * The match rules (jgt::rules_for(true)): real KOs (jsp_game.cpp's damage cap is off), no refill, the 300 s timer, no Unlimited Stamina,
 * no cooldown switch, no Infinite Victory Burst, no free camera, no position resets or key line, no dummy: the CPU fights at stars that
 * match the level when neither the ghost nor its house ghost has an answer. The player's Training settings are saved when the match
 * begins and put back as they were on Back to Training, Return to main menu or when ghost mode is refused.
 * The timer: Training's fights run with 0 (Unlimited) in the battle settings; the game's Restart reads them again, so a ghost match writes
 * the game's 300 there before its Restart (and 0 again for Back to Training). The settings block: *(*(TOC + 0x37C)) + mode * 32 + 4, field
 * +0x18 (the lifted getter 0x00270A9C, 0x00270CD8 / 0x00155274 the mode block, 0x00270D1C the write; ASSUMPTION: measured on the US disc).
 *
 * Offline only: every ghost row is refused (locked, "Offline only") and a ghost in play is let go at once while a rollback run or session,
 * the online lobby, an online battle mode or a native online fight is on (jgt::offline). The Training menu itself is off then too. Nothing
 * here is written to play_settings.txt except JSP_GHOST_RECORD (the "Record my fights" row, off by default, after its consent step);
 * JSP_GHOST_PLAY is never written, so ghost mode never blocks a later online session.
 * Ghosts: <exe folder>\ghosts\*.jghost and <exe folder>\..\ghosts\*.jghost (the player's PC only; read once per pause when needed).
 * US 1.00 only (jsp_region.h), like the Training menu. */
#include "jsp_region.h"
#if JSP_US_CODE
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <map>
#include <vector>
#include "jsp_ghost_gt.h"
#include "jsp_ghost_rec.h"
#include "jsp_settings.h"
/* CREATIVE CONTROL (GHOST_CREATIVE_CONTROL_DESIGN.md, lane 4 = this glue). FIRST VERSION (owner ruling 13.S): every ghost match feeds lane 1's
 * per-match counts (jgs::MatchStats, ghost_stats.txt beside ghost_progress.txt; always on for ghost matches, owner 13.R.2: counts only, no
 * inputs or positions; "Delete my recordings" clears them), the after-match panel shows lane 1's advice from those counts (Advice 1-3:
 * Cross = the one-press drill of jgd::from_advice through gt0's Practice this setup, or the ghost setting it names; Square = the ghost
 * setting; Triangle = Why?), the Ghost category gets "Style: <preset>" and "My Ghost..." (lane 5's Workshop model, jgw::Model, whose
 * jgw::Host is implemented here: the per-ghost .jgtune profile of lane 3, compiled to lane 2's jgh::Tune and handed to the live Policy),
 * and "What would my ghost do here?" shows the live situation with and without the edits. In a ghost match a change asks the game's
 * Restart (the edits play from the restarted match); in practice and drills it plays from the next decision.
 * NEXT VERSION (in the notes): the situation picker, only-answer-here (jgh::Filter), per-exchange reset and goals, saved drills and their
 * codes, Replay this exact moment (jsp_ghost_drill.h has them, host-tested), the preview for a chosen situation, picking training data.
 * REBUILD MY GHOST (the owner 2026-11-30: "will players be able to turn their ghost recording data on for online battles ... can you try to
 * make it right now?"): the Workshop's Rebuild row (lane 5's Model, rebuild lane) runs lane 3's C++ builder (jgb::Job, its own thread) over
 * the player's OWN side of their recordings in run\ghost_rec (offline, and the online rollback _net files when "Also record online
 * matches" is on; never an _opp file, never another player's tag), only from the pause menu in offline 1 Player Training and not during a
 * ghost match. The new file is written beside the old one (<ghost>.new); on success the old one is kept as <ghost>.old, the new one takes
 * its name, the list and the profile are read again (the .jgtune edits are kept, also when the id changed), and the driver is re-armed
 * here on the pad-read thread (it plays from the next fight). A cancel, a failure or the pause closing keeps the old ghost. Nothing is
 * uploaded.
 * The other lanes' headers: while they are not all merged the block compiles out (the gt0 rows stay as they were); JSP_GHOST_CC_REQUIRED=1
 * (the integration build: lane 4's merge sets it as the default below) turns a missing header into a hard #error, so a release can never
 * quietly ship without the feature. */
#ifndef JSP_GHOST_CC_REQUIRED
#define JSP_GHOST_CC_REQUIRED 1
#endif
#if defined(__has_include)
#if __has_include("jsp_ghost_stats.h") && __has_include("jsp_ghost_advice.h") && __has_include("jsp_ghost_tune.h") && __has_include("jsp_ghost_profile.h")     && __has_include("jsp_ghost_reclist.h") && __has_include("jsp_ghost_build.h") && __has_include("jsp_ghost_ui.h") && __has_include("jsp_ghost_drill.h")
#define JSP_GT_CC 1
#endif
#endif
#ifndef JSP_GT_CC
#define JSP_GT_CC 0
#endif
#if JSP_GHOST_CC_REQUIRED && !JSP_GT_CC
#error "ghost creative control: a lane header is missing (jsp_ghost_stats/advice/tune/profile/reclist/build/ui/drill.h)"
#endif
#if JSP_GT_CC
#include <ctime>
#include "jsp_ghost_stats.h"
#include "jsp_ghost_advice.h"
#include "jsp_ghost_tune.h"
#include "jsp_ghost_profile.h"
#include "jsp_ghost_drill.h"
#include "jsp_ghost_ui.h"
#include "jsp_ghost_build.h"
#include "jsp_ghost_reclist.h"
#include <memory>
#endif
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "ppu_recomp.h"
#include "jsp_hook_chain.h"

extern "C" int jsp_session_on(void);                  // jsp_game.cpp: a rollback run, a running session or a re-run tick
extern "C" int jsp_tr_active(void);                   // jsp_game.cpp: plain Training, no session
extern "C" int jsp_training_active(void);             // jsp_game.cpp: Training at all
extern "C" int jsp_tr_fight(void);                    // the fight HUD is up
extern "C" int jsp_tr_paused(void);                   // the game's pause menu is up
extern "C" int jsp_tr_two_players(void);              // Training with 2 Players
extern "C" int jsp_tr_flag(int which, int set);       // 0 Unlimited Stamina, 1 Free Camera
extern "C" int train_opt_value(int what, int set);    // feat_training_opts.cpp: 0 CPU Level, 1 CPU Behavior, 2 Support cooldown off, 3 Burst
extern "C" uint32_t jsp_ghost_mode_vt(void);          // jsp_ghost_rec.cpp: the battle mode object's class
extern "C" int jsp_ghost_rec_runtime(int play_on, int record_on);
extern "C" int jsp_tr_undummy(void);                // jsp_game.cpp: the dummy's pads back on the CPU driver
extern "C" int jsp_tr_redummy(void);                // jsp_game.cpp (review G2): those pads the dummy again (practice rules only)
extern "C" int jsp_tr_pause_info(int* depth, int* row);   // jsp_game.cpp: the game's pause menu (depth 1 = its Yes / No box)
extern "C" int jsp_tr_fighters(uint32_t* health, uint32_t* place, int* slot, int* team, int max);   // jsp_game.cpp: health objects and places
extern "C" int jsp_setting_get(const char* key, char* out, int n);
extern "C" void jsp_setting_set_live(const char* key, const char* value);
extern "C" __attribute__((weak)) int jsp_net_lobby_phase(void);
extern "C" __attribute__((weak)) int jsp_native_fight_online(void);
extern "C" __attribute__((weak)) int jsp_fight_end_state(void);   // jsp_fight_hash.cpp: the round result (1 red won, 2 blue, 3 time up)
extern "C++" bool jsp_ghost_gt_arm(const char* path, const char* house, int level, std::string* why);   // jsp_ghost.cpp
extern "C" void jsp_ghost_gt_disarm(const char* why);
extern "C" void jsp_ghost_gt_level(int level);
extern "C" int jsp_ghost_gt_live(void);
extern "C" int jsp_ghost_gt_begin(void);
extern "C++" bool jsp_ghost_gt_now(const jgh::Ghost** gh, const jgh::Ghost** house, jgh::Obs* me, jgh::Obs* opp, int32_t* vg, int* prev, jgh::Stats* st);
extern "C++" bool jsp_ghost_gt_act(jgh::Action* out);   // jsp_ghost.cpp (GT1): the action the ghost plays now
extern "C" void train_opt_reset(int kind);             // feat_training_opts.cpp: 1 the start positions, 3 the CPU comes to Player 1
#if JSP_GT_CC
extern "C++" bool jsp_ghost_gt_arm(const char* path, const char* house, int level, std::string* why, const jgh::Tune* tune);   // jsp_ghost.cpp (lane 2)
extern "C++" void jsp_ghost_gt_tune(const jgh::Tune* tune);   // lane 2: the live Policy's tune from its next decision (copied; nullptr = none)
extern "C++" void jsp_ghost_gt_filter(const jgh::Filter* f);  // lane 2: the drill filter (NEXT VERSION; the first version keeps nullptr)
#endif
extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
namespace jps { std::string io_path(); bool io_load(std::string& text, std::string& note); bool io_save(const std::string& text, std::string& err); }

namespace {

constexpr uint32_t kSetup = 0x009540E4u, kToc = 0x008D3888u, kOnlineVt = 0x00878A70u;
extern "C" int jsp_ghost_gt_slot(void);   // jsp_ghost.cpp: THE DRIVER SEAM, the slot the ghost plays (2; 0 in the Phase 1 test layout)
bool plausible(uint32_t p) { return p >= 0x10000u && p < 0xF0000000u && !(p & 3u); }
// the ghost's fighter: the opponent's (slot 2), or Player 1's in the Phase 1 test layout (JSP_GHOST_SLOT=0)
int opp_char() { return (int)vm_read32(kSetup + 0x2Cu * (uint32_t)jsp_ghost_gt_slot() + 0x0C); }
void say(const char* f, const char* a = "", const char* b = "") { std::printf("[ghostgt] "); std::printf(f, a, b); std::printf("\n"); std::fflush(stdout); }

jgt::Gate gate_now()
{
    jgt::Gate g;
    g.session = jsp_session_on() != 0;
    g.lobby = jsp_net_lobby_phase && jsp_net_lobby_phase() != 0;
    g.online_mode = jsp_ghost_mode_vt() == kOnlineVt;
    g.native_online = jsp_native_fight_online && jsp_native_fight_online() != 0;
    return g;
}

// ---- the battle settings' time limit (see the header) ----
uint32_t time_ea()
{
    const uint32_t p = vm_read32(kToc + 0x37Cu); if (!plausible(p)) return 0;
    const uint32_t s = vm_read32(p); if (!plausible(s)) return 0;
    const uint32_t q = vm_read32(kToc - 0x3CB4u); if (!plausible(q)) return 0;
    const uint32_t m = vm_read32(q); if (!plausible(m)) return 0;
    const uint32_t idx = vm_read32(m + 0xCu); if (idx > 31) return 0;
    return s + idx * 32u + 4u + 0x18u;
}
// ---- GT1: the live fight timer (jsp_ghost_gt.h TimerFix; run g8 showed the battle settings alone never reach the restarted fight) ----
std::atomic<uint32_t> g_rule{0};   // the fight's time rule object (class 0x00879730), seen through its update's indirect call (jsp_gt_icall)
jgt::TimerFix g_tfix;
int g_end_state = -1;              // the round result seen last in this ghost match (jsp_fight_end_state)
// TEST ONLY (in-game proof of a KO end in a reasonable time): JSP_GT_TEST_LOWHP=<per mille> holds every fighter's health at most that share
// of its maximum during a ghost match, so a hit KOs. Off (0) unless the variable is set; never written by any menu.
int test_lowhp() { static const int v = [] { const char* e = std::getenv("JSP_GT_TEST_LOWHP"); const int k = e ? std::atoi(e) : 0; return k > 0 && k < 1000 ? k : 0; }(); return v; }
uint32_t g_health[8]; std::atomic<int> g_nhealth{0};
// TEST ONLY (smoke runs of many fights): JSP_GT_TEST_TIME=<s> gives a ghost match that limit instead of the game's 300 s
int test_time() { static const int v = [] { const char* e = std::getenv("JSP_GT_TEST_TIME"); const int k = e ? std::atoi(e) : 0; return k >= 10 && k <= 999 ? k : jgt::kStandardTime; }(); return v; }
void test_lowhp_step(bool on)
{
    const int pm = test_lowhp();
    if (!pm) return;
    if (!on) return;
    static unsigned said = 0;
    const int n = g_nhealth.load();
    for (int i = 0; i < n && i < 8; i++) {
        const uint32_t h = g_health[i];
        if (!plausible(h) || vm_read32(h) != 0x00875198u) continue;
        const int32_t hp = (int32_t)vm_read32(h + 0x90), mx = (int32_t)vm_read32(h + 0x98);
        if (mx <= 0) continue;
        const int32_t cap = mx * pm / 1000 < 1 ? 1 : mx * pm / 1000;
        if (hp > cap) { vm_write32(h + 0x90, (uint32_t)cap); if (said++ < 12) { std::printf("[ghostgt] TEST JSP_GT_TEST_LOWHP: health %08X %d -> %d (of %d)\n", h, hp, cap, mx); std::fflush(stdout); } }
    }
}
void timer_step(bool fight, int want)
{
    const uint32_t r = g_rule.load();
    if (!r) return;
    if (!plausible(r) || vm_read32(r) != jgt::kRuleVt) { g_rule = 0; g_tfix.forget(); return; }
    if (!fight) return;
    jgt::RuleTime t;
    t.t0 = vm_read32(r + 0x14); t.t1 = vm_read32(r + 0x18); t.secs = vm_read32(r + 0x1C); t.unlimited = vm_read32(r + 0x28);
    t.c0 = vm_read32(r + 0x2C); t.c1 = vm_read32(r + 0x30);
    const uint32_t q = vm_read32(0x008DE024u);   // func_00717C9C: *(*(TOC2 - 0x5834) + 4), the ticks a game second
    const uint32_t rate = plausible(q) ? vm_read32(q + 4u) : 0u;
    const jgt::TimerWrite w = g_tfix.step(want, rate, r, t);
    if (!w.write) return;
    vm_write32(r + 0x14, w.v.t0); vm_write32(r + 0x18, w.v.t1); vm_write32(r + 0x1C, w.v.secs); vm_write32(r + 0x28, w.v.unlimited);
    const uint32_t wp = vm_read32(0x008CBDF8u);   // func_00030A14: the battle world, +8 its time limit (read for the log only)
    const uint32_t world = plausible(wp) ? vm_read32(wp) : 0u;
    std::printf("[ghostgt] fight timer %08X: %s (rate %u, counter %u, limit %u ticks, %u s, unlimited %u; world time %d)\n", r, w.why, rate, t.c1,
                w.v.t1, w.v.secs, w.v.unlimited, plausible(world) ? (int)vm_read32(world + 8) : -1);
    std::fflush(stdout);
}
// ---- GT1: no rewards for a ghost match (the owner: "1v1, no rewards"; run g9b showed the game's Results screen granting "Earned JP 40") ----
// The save's reward fields (jsp_unlock.cpp's layout: the live save buffer *(*(0x0095B90C)); +0x29A88 lifetime J-Points, +0x29A8C spendable
// J-Points, +0x29A90/94/98 the Friendship / Effort / Triumph gauges, +0x29A9C.. owned characters and supports, coins to +0x29ADF; +0x29B54
// titles and player icons to +0x29C10; +0x49810 the card bits) are copied when a ghost match starts. From then until the player is back in
// a fight (or Training is left) every indirect call of the game compares the J-Points words and, on any change, puts the whole copy back
// at once: in the live buffer, before any later call (a save write) can see it, as jsp_unlock.cpp edits it (the game stamps its own
// checksum when it saves). The Results screen still shows (its numbers are drawn from its own copy). Ghost matches only: practice, drills,
// Free Battle and every other mode are never guarded.
// ASSUMPTION: the grant call itself was not found by static search (no direct store to these offsets in the lifted code); the first
// change logs the call that came right after it, to find it later.
struct RewardSpan { uint32_t off, len; };
constexpr RewardSpan kRewardSpans[] = { { 0x29A88u, 0x58u }, { 0x29B54u, 0xBCu }, { 0x49810u, 0x3Cu } };
constexpr uint32_t kRewardBytes = 0x58u + 0xBCu + 0x3Cu;
uint8_t g_reward_copy[kRewardBytes];
std::atomic<uint32_t> g_reward_buf{0};   // the live save buffer the copy is of (0: the guard is off)
std::atomic<int> g_reward_restores{0};
uint32_t save_buf()
{
    const uint32_t s = vm_read32(0x0095B90Cu); if (!plausible(s)) return 0;
    const uint32_t b = vm_read32(s); return plausible(b) ? b : 0;
}
void reward_guard_on()
{
    const uint32_t b = save_buf();
    if (!b || g_reward_buf.load()) return;
    uint32_t k = 0;
    for (const RewardSpan& s : kRewardSpans) for (uint32_t i = 0; i < s.len; i++) g_reward_copy[k++] = vm_read8(b + s.off + i);
    g_reward_buf.store(b);
    std::printf("[ghostgt] rewards guarded for this ghost match (J-Points %u / %u)\n", vm_read32(b + 0x29A88u), vm_read32(b + 0x29A8Cu)); std::fflush(stdout);
}
void reward_guard_off(const char* why)
{
    const uint32_t b = g_reward_buf.exchange(0);
    if (!b) return;
    std::printf("[ghostgt] reward guard off (%s): J-Points %u / %u, %d grant(s) undone\n", why, vm_read32(b + 0x29A88u), vm_read32(b + 0x29A8Cu), g_reward_restores.exchange(0));
    std::fflush(stdout);
}
void reward_guard_icall(uint32_t target)
{
    const uint32_t b = g_reward_buf.load(std::memory_order_relaxed);
    if (!b) return;
    auto rd = [](const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; };
    if (vm_read32(b + 0x29A88u) == rd(g_reward_copy) && vm_read32(b + 0x29A8Cu) == rd(g_reward_copy + 4) && vm_read32(b + 0x29A90u) == rd(g_reward_copy + 8)
        && vm_read32(b + 0x29A94u) == rd(g_reward_copy + 12) && vm_read32(b + 0x29A98u) == rd(g_reward_copy + 16) && target != 0xFFFFFFFFu) return;
    uint32_t k = 0, changed = 0;
    for (const RewardSpan& s : kRewardSpans) for (uint32_t i = 0; i < s.len; i++, k++) if (vm_read8(b + s.off + i) != g_reward_copy[k]) { vm_write8(b + s.off + i, g_reward_copy[k]); changed++; }
    if (!changed) return;
    if (g_reward_restores.fetch_add(1) < 4) { std::printf("[ghostgt] a ghost match's reward was undone (J-Points back to %u; the next call 0x%08X)\n", rd(g_reward_copy), target); std::fflush(stdout); }
}
// Review blocker (no rewards): the undo above runs at the next indirect call or tick, so a save written in between would keep the grant.
// The save manager's update func_0014E898 (jsp_unlock.cpp: the function the table calls; its request machine func_00400194 restamps the
// checksum through func_003FF850 and writes the file) is wrapped: before AND after it, while the guard is on, the copy is put back and the
// checksum restamped (func_003F91E0 mode 1, as jsp_unlock.cpp / jsp_roster.cpp do), so every image the game writes carries the old values.
typedef void (*save_fn_t)(ppu_context*);
save_fn_t g_orig_save_update = nullptr;
std::atomic<int> g_save_reapplied{0};
void reward_reapply(ppu_context* c, const char* when)
{
    const uint32_t b = g_reward_buf.load();
    if (!b) return;
    const uint32_t s = vm_read32(0x0095B90Cu);
    if (!plausible(s) || vm_read32(s) != b) return;   // not the buffer the copy is of
    uint32_t k = 0, changed = 0;
    for (const RewardSpan& sp : kRewardSpans) for (uint32_t i = 0; i < sp.len; i++, k++) if (vm_read8(b + sp.off + i) != g_reward_copy[k]) { vm_write8(b + sp.off + i, g_reward_copy[k]); changed++; }
    if (!changed) return;
    ppu_context t = *c; t.gpr[3] = s; t.gpr[4] = 1;
    func_003F91E0(&t);   // restamp the checksum over the old values
    if (g_save_reapplied.fetch_add(1) < 4) { std::printf("[ghostgt] save update (%s): a ghost match's reward put back and the checksum restamped (%u bytes)\n", when, changed); std::fflush(stdout); }
}
void save_update_gt(ppu_context* c)
{
    reward_reapply(c, "before");
    g_orig_save_update(c);
    reward_reapply(c, "after");
}
// run g9b: our 300 s ran out (the fight's time rule: counter at its limit while it has one we set)
bool rule_time_up()
{
    const uint32_t r = g_rule.load();
    if (!r || !g_tfix.ours() || vm_read32(r) != jgt::kRuleVt || vm_read32(r + 0x28) != 0) return false;
    const uint32_t t1 = vm_read32(r + 0x18), c1 = vm_read32(r + 0x30);
    return t1 > 0 && c1 >= t1;
}
// FIX (pre-push review G-T1): the practice time limit (and where it was) from before the first ghost-match write, put back on EVERY way out
// of ghost mode (Back to Training, Return to main menu, Re-select, the offline gate, Training left), not only on a declined request.
uint32_t g_rest_ea = 0, g_rest_val = 0;
bool set_time(int secs, int* was)
{
    const uint32_t ea = time_ea();
    if (!ea) { say("the battle settings were not found: the time limit is unchanged"); return false; }
    if (secs > 0 && !g_rest_ea) { g_rest_ea = ea; g_rest_val = vm_read32(ea); }
    if (was) *was = (int)vm_read32(ea);
    vm_write32(ea, (uint32_t)secs);
    char b[48]; std::snprintf(b, sizeof b, "%d s", secs); say("battle settings time limit -> %s", b);
    return true;
}

void restore_time(const char* why)
{
    if (!g_rest_ea) return;
    vm_write32(g_rest_ea, g_rest_val);
    char b[48]; std::snprintf(b, sizeof b, "%u s", g_rest_val); say("battle settings time limit put back to %s (%s)", b, why);
    g_rest_ea = 0;
}

// ---- Training's settings ----
jgt::TrainState state_now()
{
    jgt::TrainState t;
    t.stamina = jsp_tr_flag(0, -1); t.freecam = jsp_tr_flag(1, -1);
    t.nocool = train_opt_value(2, -1); t.burst = train_opt_value(3, -1);
    t.stars = train_opt_value(0, -1); t.behavior = train_opt_value(1, -1);
    return t;
}
void state_set(const jgt::TrainState& t)
{
    const jgt::TrainState n = state_now();
    if (n.stamina != t.stamina) jsp_tr_flag(0, t.stamina);
    if (n.freecam != t.freecam) jsp_tr_flag(1, t.freecam);
    if (n.nocool != t.nocool) train_opt_value(2, t.nocool);
    if (n.burst != t.burst) train_opt_value(3, t.burst);
    if (n.stars != t.stars) train_opt_value(0, t.stars);
    if (n.behavior != t.behavior) train_opt_value(1, t.behavior);
}

// ---- the ghosts on this PC ----
struct Item { jgt::Entry e; bool ok = false; std::string why; };
std::vector<std::string> ghost_dirs()
{
    std::vector<std::string> v;
#ifdef _WIN32
    char p[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameA(NULL, p, sizeof p);
    if (n && n < sizeof p) {
        std::string s(p, n);
        const size_t sl = s.find_last_of("\\/");
        const std::string exe = sl == std::string::npos ? std::string(".") : s.substr(0, sl);
        v.push_back(exe + "\\ghosts");
        const size_t up = exe.find_last_of("\\/");
        if (up != std::string::npos) v.push_back(exe.substr(0, up) + "\\ghosts");
    }
#endif
    return v;
}
std::vector<Item> scan(int ch)
{
    std::vector<Item> out, bad;
#ifdef _WIN32
    // review: the scan is bounded: at most kScanFiles files looked at and kScanBytes read in all (each file at most jgh::kMaxFile)
    constexpr int kScanFiles = 64; constexpr uint64_t kScanBytes = 64ull << 20;
    int seen = 0; uint64_t read_bytes = 0;
    for (const std::string& d : ghost_dirs()) {
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((d + "\\*.jghost").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            if (++seen > kScanFiles || read_bytes + fd.nFileSizeLow > kScanBytes) { if (seen == kScanFiles + 1) say("ghosts folder: more than %s files, the rest are skipped", "64"); break; }
            read_bytes += fd.nFileSizeLow;
            const std::string name = fd.cFileName, path = d + "\\" + name;
            if (!jgt::is_ghost_name(name) || fd.nFileSizeHigh || fd.nFileSizeLow > jgh::kMaxFile) continue;
            std::vector<uint8_t> b;
            if (FILE* f = std::fopen(path.c_str(), "rb")) { b.resize(fd.nFileSizeLow); b.resize(std::fread(b.data(), 1, b.size(), f)); std::fclose(f); }
            Item it; std::string why;
            if (jgt::entry_of(path, b.data(), b.size(), ch, &it.e, &why)) { it.ok = true; out.push_back(it); continue; }
            // refused: shown dimmed only when its header says it is this fighter's (or it cannot be read at all)
            const int hc = b.size() >= 24 && !std::memcmp(b.data(), "JGHOST\r\n", 8) ? (int)jgh::rd16(b.data() + 22) : -1;
            if (hc >= 0 && hc != ch) continue;
            it.e.path = path; it.e.alias = name.substr(0, name.size() - 7); it.e.character = hc;
            it.why = (why.rfind("built for gameplay", 0) == 0 || why == "key schema" || why.rfind("format version", 0) == 0) ? "Needs update" : "Can't read file";
            say("ghost %s refused: %s", name.c_str(), why.c_str());   // review: file names only in logs (support bundles)
            bad.push_back(it);
        } while (FindNextFileA(h, &fd));
        FindClose(h);
    }
#endif
    std::vector<jgt::Entry> es; for (const Item& i : out) es.push_back(i.e);
    jgt::sort_entries(&es);
    std::vector<Item> v;
    for (const jgt::Entry& e : es) { Item i; i.e = e; i.ok = true; v.push_back(i); }
    for (const Item& i : bad) v.push_back(i);
    return v;
}

// ---- state (all on the pad-read thread: the menu, the tick and the driver share it) ----
jgt::Flow g_flow;
jgt::Rules g_rules;
jgt::Consent g_consent;
jgt::Consent g_online;              // GT1: "Also record online matches" (JSP_GHOST_RECORD_ONLINE), only with g_consent on
bool g_consent_read = false;
std::vector<Item> g_list; int g_list_char = -2; int g_pick = 0;
std::string g_armed_path;           // the ghost the driver holds
int g_go = 0;                       // a game row the menu is to do after the last change
int g_time_was = -1;                // the time limit before a pending request wrote one
int g_gen = 0;                      // the menu model's generation
bool g_last_match = false, g_last_two = false;
bool g_was_live = false;            // the driver played last tick (the match's end is counted on the edge)
jgh::Obs g_end_me, g_end_op;        // the last situation of the match in play
int g_wins = 0, g_losses = 0;
std::string g_val;                  // the returned value text
// GT1: the after-match panel and "Practice this"
jgt::MatchLog g_log;                // this ghost match so far
jgt::Report g_report; bool g_have_report = false;   // the last finished ghost match's panel
// GT1: the panel in a match is this match so far (once the ghost has hit), else the last finished match; the drill keeps the one it was asked from
jgt::Report panel_report();
bool have_panel();
jgt::Report g_drill_report;
unsigned long long g_commit_at = 0;   // a Restart request's Yes, until the reload is seen
jgt::YesEdge g_yes_edge; bool g_yes_seen = false;   // SGM: Cross on the Restart box's Yes, seen on Player 1's pad read (jsp_gt_pad)
jgt::RestartWatch g_rwatch;           // the reload that confirms it (from the pause going away; ticks, not a wall-clock window)
int g_commit_req = 0, g_commit_level = 2, g_prev_level = 2;
bool g_run_match = false;           // the driver's current run is a ghost match (not a drill)
bool g_counted = false;             // this ghost match's end is counted (g9b: the driver stays on through the game's Results screen)
// g15: after the Results the game shows its after-match list, not its pause: its row 3 is View Replay, not Restart, so no ghost row may
// ask the game for a Restart there (the player picks the game's Rematch first; the panel stays readable)
bool post_match() { return g_counted && !jsp_tr_fight(); }
jgt::Report panel_report()
{
    if (g_flow.drill()) return g_drill_report;
    if (g_run_match && !g_counted) { const jgt::Report r = g_log.report(); if (r.have) return r; }
    return g_report;
}
bool have_panel() { return g_flow.drill() || g_have_report || (g_run_match && !g_counted && g_log.report().have); }
int g_last_result = 0, g_last_end = -1;
int g_place_kind = 0; unsigned long long g_place_at = 0;   // a drill's placement still to do (train_opt_reset kind) and from when

// ---- GT1: your record against each ghost (jgt::Progress, ghost_progress.txt beside play_settings.txt), the level each ghost was last
// played at this session, "Delete my recordings" ----
jgt::Progress g_prog; bool g_prog_read = false;
std::map<std::string, int> g_lv_mem;   // ghost file -> the level chosen for it (this session)
jgt::Confirm g_del;
jgt::BoxNudge g_nudge;                 // the game's Restart box: its cursor moved to Yes once per request (jsp_gt_pad)
bool g_explain_shown = false;          // the explainer was on screen in this pause (marked seen when the menu closes)
int g_rec_files = -1;                  // recordings on this PC (counted when the menu opens; -1 not yet)
std::string progress_path()
{
    const std::string p = jps::io_path();
    const size_t sl = p.find_last_of("\\/");
    return (sl == std::string::npos ? std::string(".") : p.substr(0, sl)) + "\\ghost_progress.txt";
}
void read_progress()
{
    if (g_prog_read) return;
    g_prog_read = true;
    std::string t;
    if (FILE* f = std::fopen(progress_path().c_str(), "rb")) { char b[4096]; size_t n; while ((n = std::fread(b, 1, sizeof b, f)) > 0 && t.size() < 262144) t.append(b, n); std::fclose(f); }
    g_prog = jgt::Progress::parse(t);
}
void save_progress()
{
    const std::string p = progress_path(), tmp = p + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) { say("ghost record not saved: %s cannot be written", "ghost_progress.txt.tmp"); return; }
    const std::string t = g_prog.text();
    bool ok = std::fwrite(t.data(), 1, t.size(), f) == t.size();
    if (std::fclose(f) != 0) ok = false;   // review: a failed close (disk full) is a failed save
#ifdef _WIN32
    if (!ok || !MoveFileExA(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING)) { std::remove(tmp.c_str()); say("ghost record not saved: %s", "ghost_progress.txt"); }
#else
    if (!ok || std::rename(tmp.c_str(), p.c_str())) { std::remove(tmp.c_str()); say("ghost record not saved: %s", "ghost_progress.txt"); }
#endif
}
std::string rec_dir()
{
#ifdef _WIN32
    char p[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameA(NULL, p, sizeof p);
    if (!n || n >= sizeof p) return "";
    std::string s(p, n);
    const size_t sl = s.find_last_of("\\/");
    return (sl == std::string::npos ? std::string(".") : s.substr(0, sl)) + "\\run\\ghost_rec";
#else
    return "";
#endif
}
// counts (del false) or deletes (del true) the recordings (*.csv in run\ghost_rec); returns how many; a file being written is skipped
int recordings(bool del)
{
    int n = 0;
#ifdef _WIN32
    const std::string d = rec_dir();
    if (d.empty()) return 0;
    for (const char* pat : { "\\*.csv", "\\*.csv.part" }) {   // review nit: the recorder's unfinished files (temp name) go too
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((d + pat).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) continue;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::string nm = fd.cFileName;
        if (pat[3] == 'c' && pat[6] == '\0' && nm.size() > 5 && nm.compare(nm.size() - 5, 5, ".part") == 0) continue;   // counted by the second pattern
        if (!del) { n++; continue; }
        if (DeleteFileA((d + "\\" + nm).c_str())) n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    }
#else
    (void)del;
#endif
    return n;
}

void ensure_list()
{
    const int ch = opp_char();
    if (ch == g_list_char) return;
    g_list_char = ch; g_list = scan(ch); g_pick = 0;
    for (size_t i = 0; i < g_list.size(); i++) if (g_list[i].ok && g_list[i].e.path == g_armed_path) g_pick = (int)i;
    g_gen++;
}
const Item* picked() { return g_pick >= 0 && g_pick < (int)g_list.size() ? &g_list[(size_t)g_pick] : nullptr; }
std::string house_for(const Item& it)
{
    if (it.e.house) return "";
    for (const Item& i : g_list) if (i.ok && i.e.house && i.e.character == it.e.character) return i.e.path;
    return "";
}
bool arm_driver(const char* why)
{
    const Item* it = picked();
    if (!it || !it->ok) return false;
    std::string w;
#if JSP_GT_CC
    void cc_arm_tune(const jgh::Tune** t);   // the picked ghost's edits at the level it is armed at (below)
    const jgh::Tune* tune = nullptr; cc_arm_tune(&tune);
    if (!jsp_ghost_gt_arm(it->e.path.c_str(), house_for(*it).c_str(), g_flow.next_level(), &w, tune)) { say("ghost %s refused: %s", it->e.alias.c_str(), w.c_str()); return false; }
    if (tune) say("ghost armed with your edits (its .jgtune profile)");
#else
    if (!jsp_ghost_gt_arm(it->e.path.c_str(), house_for(*it).c_str(), g_flow.next_level(), &w)) { say("ghost %s refused: %s", it->e.alias.c_str(), w.c_str()); return false; }
#endif
    g_armed_path = it->e.path;
    say("ghost armed (%s)", why);
    return true;
}
void all_off(const char* why)
{
    if (g_flow.armed() || g_flow.live() || g_flow.pending()) { say("ghost mode off: %s", why); }
    if (g_flow.pending() && g_time_was >= 0) set_time(g_time_was, nullptr);
    g_flow.off(); g_time_was = -1; g_go = 0;
#if JSP_GT_CC
    void cc_off();   // below: our restart request and the advice drill end with ghost mode
    cc_off();
#endif
    restore_time(why);
    jsp_ghost_gt_disarm(why);
}
bool usable(std::string* why)
{
    const jgt::Gate g = gate_now();
    if (!jgt::offline(g)) { *why = "Offline only"; return false; }
    if (jsp_tr_two_players()) { *why = "1 Player only"; return false; }
    return true;
}
void read_consent()
{
    if (g_consent_read) return;
    g_consent_read = true;
    char v[8] = {};
    g_consent = jgt::Consent(jsp_setting_get("JSP_GHOST_RECORD", v, sizeof v) && v[0] == '1');
    char o[8] = {};
    g_online = jgt::Consent(g_consent.on() && jsp_setting_get("JSP_GHOST_RECORD_ONLINE", o, sizeof o) && o[0] == '1');
}
// one play_settings.txt key on (1) or removed, and live
void save_key(const char* key, bool on, const char* what)
{
    std::string text, note, err;
    if (!jps::io_load(text, note)) { say("%s: the settings file cannot be read: %s", what, note.c_str()); }
    else {
        jps::File f = jps::File::parse(text);
        if (on) f.set(key, "1"); else f.erase(key);
        if (!jps::io_save(f.text(), err)) say("%s: not saved: %s", what, err.c_str());
    }
    jsp_setting_set_live(key, on ? "1" : "");
}
void save_record(bool on)
{
    save_key("JSP_GHOST_RECORD", on, "Record my fights");
    jsp_ghost_rec_runtime(-1, on ? 1 : 0);
    say("Record my fights %s", on ? "on (the player agreed in the Training menu)" : "off");
    if (!on && g_online.on()) { g_online = jgt::Consent(false); save_key("JSP_GHOST_RECORD_ONLINE", false, "Also record online matches"); say("Also record online matches off (Record my fights is off)"); }
}

#if JSP_GT_CC
int cc_nadv();   // the Advice lines there are (below)
// CREATIVE CONTROL: the same rows plus Style and My Ghost... under Level, and Advice 1-3 in the after-match panel (lane 5's rows_cc)
std::vector<int> rows_now() { return jgt::rows_cc(g_flow.live(), g_flow.drill(), have_panel(), jgt::online_row(g_consent), cc_nadv()); }
#else
std::vector<int> rows_now() { return jgt::rows_for(g_flow.live(), g_flow.drill(), have_panel(), jgt::online_row(g_consent)); }
#endif
int id_of(int row) { const std::vector<int> r = rows_now(); return row >= 0 && row < (int)r.size() ? r[(size_t)row] : -1; }

jgt::Think think_now(jgh::Stats* st)
{
    const jgh::Ghost* gh = nullptr; const jgh::Ghost* hs = nullptr; jgh::Obs me, op; int32_t vg = -1; int prev = jgh::kU; jgh::Stats s;
    jgt::Think t;
    const bool have = jsp_ghost_gt_now(&gh, &hs, &me, &op, &vg, &prev, &s);
    if (st) *st = s;
    if (have && gh) t = jgt::what_would(*gh, hs, me, op, vg, prev < 0 ? jgh::kU : prev);
    return t;
}

// ---- CREATIVE CONTROL (lane 4 glue; see the header comment). All on the pad-read thread, like the rest of this file. ----
#if JSP_GT_CC
jgs::MatchStats g_ms;                   // this ghost match's counts (lane 1), fed with g_log
int32_t g_p1_buttons = -1;              // Player 1's pad word last read (jsp_gt_pad), for the support-call count
jgs::StatsFile g_sf; bool g_sf_read = false, g_sf_newer = false; int g_sf_gen = 0;   // ghost_stats.txt
std::string g_prof_path;                // the ghost file whose profile is loaded ("" none)
jgh::Ghost g_pghost; bool g_pghost_ok = false; std::string g_prof_id;
jgp::Profile g_prof; bool g_prof_newer = false;   // its .jgtune (a newer file version is left alone: edits then stay for this session)
jgh::Tune g_tune; int g_tune_level = 0; bool g_tune_pending = false;   // compiled for g_tune_level; pending = edited in a match, plays after its restart
int g_like_gen = 0, g_like_at = -1; jgh::Likeness g_like;   // Original play, recomputed when the tune changes
jga::Result g_adv; bool g_adv_dirty = true; std::string g_adv_key;
jgd::DrillSpec g_drill_spec; bool g_drill_cc = false;   // the drill an Advice line asked for (else gt0's Practice this spot)
bool g_cc_req = false;                  // our own Restart request: the match restarts with the edits
std::string g_cc_note;                  // a one-off line for the help bar (a refused drill)
bool g_menu_up = false;                 // the Training menu's windows are up (jsp_ghost_menu_opened / _closed): the game is paused
#endif
#if !JSP_GT_CC
void cc_new_round() {}
#endif
void log_reset()
{
    g_log.reset();
#if JSP_GT_CC
    g_ms = jgs::MatchStats();
#endif
}
#if JSP_GT_CC
std::string beside_progress(const char* name)
{
    const std::string p = progress_path();
    const size_t sl = p.find_last_of("\\/");
    return (sl == std::string::npos ? std::string(".") : p.substr(0, sl)) + "\\" + name;
}
bool read_text(const std::string& path, std::string* t, size_t cap)
{
    t->clear();
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char b[4096]; size_t n;
    while ((n = std::fread(b, 1, sizeof b, f)) > 0 && t->size() < cap) t->append(b, n);
    std::fclose(f);
    return true;
}
// .tmp, then renamed over the old file (a crash never leaves half a file)
bool save_text(const std::string& path, const std::string& text, const char* what)
{
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) { say("%s not saved: it cannot be written", what); return false; }
    bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    if (std::fclose(f) != 0) ok = false;
#ifdef _WIN32
    if (!ok || !MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) { std::remove(tmp.c_str()); say("%s not saved", what); return false; }
#else
    if (!ok || std::rename(tmp.c_str(), path.c_str())) { std::remove(tmp.c_str()); say("%s not saved", what); return false; }
#endif
    return true;
}
uint32_t today()
{
    const std::time_t t = std::time(nullptr);
    const std::tm* l = std::localtime(&t);
    return l ? uint32_t((l->tm_year + 1900) * 10000 + (l->tm_mon + 1) * 100 + l->tm_mday) : 0;
}
int player_slot() { return jsp_ghost_gt_slot() == 0 ? 2 : 0; }   // the human's slot (the Phase 1 test layout swaps them)
int player_char() { return (int)vm_read32(kSetup + 0x2Cu * (uint32_t)player_slot() + 0x0C); }

// ---- the per-match counts (owner 13.R.2: always kept for ghost matches; counts only) ----
void read_stats()
{
    if (g_sf_read) return;
    g_sf_read = true;
    std::string t;
    if (read_text(beside_progress("ghost_stats.txt"), &t, 8u << 20) && !g_sf.parse(t)) { g_sf_newer = true; say("ghost_stats.txt is from a newer game: left as it is (advice off)"); g_sf.clear(); }
    if (g_sf.dropped) { char b[16]; std::snprintf(b, sizeof b, "%u", g_sf.dropped); say("ghost_stats.txt: %s bad lines dropped", b); }
    g_sf_gen++; g_adv_dirty = true;
}
void save_stats() { if (!g_sf_newer) save_text(beside_progress("ghost_stats.txt"), g_sf.save(), "ghost_stats.txt"); }
// every fight tick of a ghost match, with the values g_log gets (me = the ghost, op = the player)
void stats_tick(const jgh::Ghost& g, const uint8_t f[jgh::kFeats], const jgh::Action* act)
{
    jgs::Tick k;
    std::memcpy(k.f, f, sizeof k.f);
    k.player_cls = jgh::state_class(g, g_end_op); k.ghost_cls = jgh::state_class(g, g_end_me);
    k.player_hp = g_end_op.hp; k.player_hp_max = g_end_op.hp_max; k.ghost_hp = g_end_me.hp; k.ghost_hp_max = g_end_me.hp_max;
    k.px = g_end_op.x; k.pz = g_end_op.z; k.gx = g_end_me.x; k.gz = g_end_me.z;
    k.ghost_family = act ? (int)jgh::family_id(*act) : 0;
    k.player_act = g_end_op.act; k.ghost_act = g_end_me.act; k.player_buttons = g_p1_buttons;
    g_ms.tick(k);
}
// the match's end: one line in ghost_stats.txt (winner: 1 the player won, 2 the ghost won, 0 unknown or a draw)
void count_stats(int winner)
{
    if (!g_ms.ticks) return;
    jgs::MatchLine l;
    l.day = today(); l.character = player_char(); l.opponent = opp_char(); l.level = g_flow.level(); l.source = "ghost";
    l.result = winner == 1 ? jgs::kWin : winner == 2 ? jgs::kLoss : jgs::kDrawOrUnknown;
    g_ms.finish();
    l.s = g_ms;
    const uint32_t mx = g_ms.hp_max ? g_ms.hp_max : (uint32_t)(g_end_op.hp_max > 0 ? g_end_op.hp_max : 0);
    l.score = jgs::score_of(l.result, g_ms.dmg_dealt, g_ms.dmg_taken, mx);
    read_stats();
    g_sf.add(l); save_stats(); g_sf_gen++; g_adv_dirty = true;
    char b[160]; std::snprintf(b, sizeof b, "%u ticks, dealt %u, taken %u, score %.3f; %u matches kept", g_ms.ticks, g_ms.dmg_dealt, g_ms.dmg_taken, l.score, (unsigned)g_sf.lines.size());
    say("ghost_stats.txt: this match counted (%s)", b);
    g_ms = jgs::MatchStats();
}
void clear_stats() { read_stats(); if (g_sf_newer) return; g_sf.clear(); save_stats(); g_sf_gen++; g_adv_dirty = true; say("ghost_stats.txt cleared (Delete my recordings)"); }

// ---- the profile of the ghost picked (lane 3's .jgtune in <ghosts folder>\tune\<id>.jgtune), its Tune (lane 2) ----
int level_now() { return g_flow.live() ? g_flow.level() : g_flow.next_level(); }
std::string tune_path()
{
    const size_t sl = g_prof_path.find_last_of("\\/");
    return (sl == std::string::npos ? std::string(".") : g_prof_path.substr(0, sl)) + "\\tune\\" + g_prof_id + ".jgtune";
}
void compile_tune(int level)
{
    g_tune = jgp::compile(g_prof, level, g_pghost_ok ? &g_pghost : nullptr);
    g_tune_level = level; g_like_gen++;
}
// the live Policy plays the edits from its next decision (only when the ghost in play is the one this profile belongs to). Lane 2's glue
// copies the tune (double-buffered) and clamps it against the ghost.
// The hand-over itself runs only in jsp_gt_tick (the pad-read thread, where the Policy reads it without a lock): this queues it.
const char* g_push_why = nullptr;
void push_tune(const char* why) { g_tune_pending = false; g_push_why = why ? why : "edited"; }
void push_tune_now()   // jsp_gt_tick only
{
    const char* why = g_push_why;
    if (!why) return;
    g_push_why = nullptr;
    if (g_prof_path.empty() || g_prof_path != g_armed_path) return;
    jsp_ghost_gt_tune(g_tune.on ? &g_tune : nullptr);
    say("ghost edits %s (%s)", g_tune.on ? "on" : "off: plays as recorded", why);
}
void ensure_profile()
{
    ensure_list();
    const Item* it = picked();
    const std::string path = it && it->ok ? it->e.path : std::string();
    if (path == g_prof_path) return;
    g_prof_path = path; g_prof = jgp::Profile(); g_prof_newer = false; g_pghost_ok = false; g_prof_id.clear(); g_adv_dirty = true; g_tune = jgh::Tune(); g_like_gen++;
    if (path.empty()) return;
    std::vector<uint8_t> b;
    if (FILE* f = std::fopen(path.c_str(), "rb")) { b.resize(jgh::kMaxFile + 1); b.resize(std::fread(b.data(), 1, b.size(), f)); std::fclose(f); }
    std::string why;
    if (b.empty() || b.size() > jgh::kMaxFile || !jgh::load(b.data(), b.size(), &g_pghost, &why)) { say("ghost edits: the ghost file cannot be read (%s)", why.c_str()); return; }
    g_pghost_ok = true;
    g_prof_id = jgp::profile_id(b.data(), b.size());   // a format 2 ghost: its idnt id (lane 3, L.5); else the body SHA
    std::string t;
    if (read_text(tune_path(), &t, 256u << 10)) {
        std::vector<std::string> log;
        if (!jgp::parse(t, &g_prof, &log)) { g_prof_newer = true; g_prof = jgp::Profile(); say("ghost edits: %s.jgtune is from a newer game: left as it is", g_prof_id.c_str()); }
        for (size_t i = 0; i < log.size() && i < 8; i++) say("ghost edits: %s", log[i].c_str());
    }
    compile_tune(level_now());
}
void save_profile()
{
    if (g_prof_id.empty() || g_prof_newer) return;
#ifdef _WIN32
    const std::string p = tune_path();
    const size_t sl = p.find_last_of('\\');
    if (sl != std::string::npos) CreateDirectoryA(p.substr(0, sl).c_str(), nullptr);   // the tune folder (an existing one is fine)
#endif
    save_text(tune_path(), jgp::save(g_prof), "the ghost edits (.jgtune)");
}
// a level change plays that level's compiled edits (Full = My best, 13.R.3)
void cc_level(int level) { ensure_profile(); if (level == g_tune_level) return; compile_tune(level); if (!g_tune_pending) push_tune("level"); }
// the edits changed (the Workshop, Style, an Advice line): saved, compiled, played now in practice / a drill, after a restart in a match
void cc_profile_changed()
{
    save_profile();
    compile_tune(level_now());
    g_adv_dirty = true; g_gen++;
    if (g_flow.live() && !post_match()) { g_tune_pending = true; say("ghost edits: they play from the restarted match"); }
    else push_tune("edited");
}
// a new round of a ghost match (our restart, the game's own Restart or Rematch): pending edits play now
void cc_new_round() { if (g_tune_pending) push_tune("the match restarted"); }

// ---- the advice (lane 1): the player's own counted matches, the player's own ghost when this is it ----
std::string tag_of_player() { char nm[64] = {}; jsp_setting_get("JSP_GHOST_NAME_P1", nm, sizeof nm); return nm[0] ? jgr::clean_name(nm) : std::string(); }
bool own_now()
{
    ensure_list();
    const Item* it = picked();
    if (!it || !it->ok || it->e.house) return false;
    const std::string tag = tag_of_player();
    return !tag.empty() && it->e.alias == tag;
}
const jga::Result& advice_now()
{
    read_stats(); ensure_profile();
    const int pc = player_char();
    const bool own = own_now() && g_pghost_ok && (int)g_pghost.character == pc;
    char k[160]; std::snprintf(k, sizeof k, "%d:%d:%d:%zu:", g_sf_gen, pc, own ? 1 : 0, g_prof.rejected.size());
    const std::string key = k + g_prof_path;
    if (!g_adv_dirty && key == g_adv_key) return g_adv;
    g_adv_dirty = false; g_adv_key = key;
    jga::Options o; o.top = 3; o.simple_only = true;
    g_adv = g_sf_newer ? jga::Result() : jga::advise(g_sf, pc, own ? &g_pghost : nullptr, g_prof.rejected, o);
    // "My best" (the preset, and Full: 13.R.3) plays the steps of the player's own best matches: kept in the profile
    if (g_adv.my_best_ok && !g_prof_id.empty() && !g_prof_newer) {
        bool same = g_prof.best_ok;
        for (int i = 0; i < jgh::kSliders; i++) if (g_prof.best[i] != jgp::clamp_step(g_adv.my_best_steps[i])) same = false;
        if (!same) {
            for (int i = 0; i < jgh::kSliders; i++) g_prof.best[i] = jgp::clamp_step(g_adv.my_best_steps[i]);
            g_prof.best_ok = true;
            if (g_prof.preset == "my_best") jgp::apply_preset(&g_prof, "my_best", g_prof.best);
            save_profile(); compile_tune(level_now());
            if (g_flow.live() && !post_match()) g_tune_pending = true; else push_tune("My best from your newest matches");
        }
    }
    return g_adv;
}
const jgh::Ghost* cc_house();
jgh::Likeness cc_likeness()
{
    ensure_profile();
    if (!g_pghost_ok) return jgh::Likeness();
    if (g_like_at == g_like_gen) return g_like;
    g_like = jgh::likeness(g_pghost, cc_house(), g_tune, level_now()); g_like_at = g_like_gen;
    return g_like;
}

// ---- drills from advice (FIRST VERSION: gt0's Practice this setup at the advice's range band) ----
void cc_start_drill(const jgd::DrillSpec& d)
{
    std::string w;
    g_cc_note.clear();
    if (!usable(&w)) return;
    if (post_match()) { g_cc_note = "After the Results: pick the game's Rematch first, then the drill from the pause menu."; return; }
    ensure_list();
    if (g_flow.drill() || g_flow.pending() || g_cc_req || !picked() || !picked()->ok) return;
    if (d.character >= 0 && d.character != opp_char()) {
        g_cc_note = "This drill is against " + jgd::fighter(d.character) + ": pick them as the opponent in Character Select.";
        say("drill refused: %s", g_cc_note.c_str()); return;
    }
    g_drill_spec = d; g_drill_cc = true;
    g_drill_report = panel_report();
    int was = -1;
    if (set_time(0, &was)) { g_time_was = was; g_go = g_flow.drill_req(); }
    if (g_go) say("Practice (from your advice): the game's Restart is asked: %s", jgd::words(d).c_str());
    else g_drill_cc = false;
}
// a ghost match asks the game's Restart so the edits play from a fair start (owner rule 3; as a level change does)
void cc_ask_restart(const char* why)
{
    if (!g_flow.live() || g_flow.pending() || g_cc_req || post_match()) return;
    int was = -1;
    if (!set_time(jgt::kStandardTime, &was)) return;
    g_time_was = was; g_cc_req = true; g_go = jgt::kGameRestart;
    say("Restart the match with these changes? (%s; the game asks Yes / No)", why ? why : "edits");
}
jgt::Panel cc_panel()
{
    jgt::Panel p;
    const jga::Result& r = advice_now();
    for (size_t i = 0; i < r.top.size() && i < 3; i++) p.advice.push_back(r.top[i]);
    p.waiting = r.waiting;
    p.like = cc_likeness();
    p.preset = g_prof.preset;
    return p;
}

constexpr const char* kSetupDone = "# setup done";   // ghost_progress.txt (design 7.8), kept by Progress as an "other" line
bool has_line(const char* l)
{
    for (std::string x : g_prog.other) { while (!x.empty() && (x.back() == '\r' || x.back() == ' ')) x.pop_back(); if (x == l) return true; }
    return false;
}
const jgh::Ghost* cc_house()
{
    const jgh::Ghost* gh = nullptr; const jgh::Ghost* hs = nullptr; jgh::Obs a, b; int32_t vg = -1; int pv = jgh::kU; jgh::Stats st;
    jsp_ghost_gt_now(&gh, &hs, &a, &b, &vg, &pv, &st);
    return g_armed_path == g_prof_path ? hs : nullptr;
}
// "What would my ghost do here?" (design 8) with lane 5's tuned_think on lane 2's shared weights (the Policy's own numbers). nullptr:
// the live situation (paused; the ghost in play). A situation (lane 5's Model: band 1 Close / 2 Mid / 3 Far, your state): its range and
// your state, with the ghost in whichever state of its own it was seen in most there (the finest trusted entry, then the most samples).
jgw::Host::PreviewOut cc_preview(const jgd::DrillSpec* sit)
{
    jgw::Host::PreviewOut o;
    ensure_profile();
    const int lv = level_now();
    if (!sit) {
        const jgt::Think live = think_now(nullptr);
        const jgh::Ghost* gh = nullptr; const jgh::Ghost* hs = nullptr; jgh::Obs a, b; int32_t vg = -1; int pv = jgh::kU; jgh::Stats st;
        if (!jsp_ghost_gt_now(&gh, &hs, &a, &b, &vg, &pv, &st) || !gh) { o.plain = o.edited = live; o.situation = "Nothing to read yet: the match has not started."; return o; }
        const bool mine = g_armed_path == g_prof_path;
        o.plain = jgw::tuned_think(*gh, hs, nullptr, live.f, lv);
        o.edited = jgw::tuned_think(*gh, hs, mine && g_tune.on ? &g_tune : nullptr, live.f, lv);
        o.situation = live.f[jgh::fD] != jgh::kU ? jgt::situation_words(live) : std::string("Nothing to read yet: the match has not started.");
        return o;
    }
    if (!g_pghost_ok) { o.situation = "No ghost picked yet."; return o; }
    static const uint8_t kD[jgd::kBands] = { 0, 1, 2, 4 };
    std::vector<int> opp;
    if (sit->your_state == jgd::kStateAny) opp = { jgh::kNeutral, jgh::kMove, jgh::kLight, jgh::kHeavy, jgh::kSpecial, jgh::kAir, jgh::kGuard };
    else if (jgd::attack_cls(sit->your_state)) opp = { jgh::kLight, jgh::kHeavy, jgh::kSpecial };
    else opp = { sit->your_state };
    const jgh::Ghost* house = cc_house();
    jgt::Think best; uint8_t bf[jgh::kFeats] = {};
    for (int sv : { jgh::kNeutral, jgh::kMove, jgh::kGuard, jgh::kLight, jgh::kHeavy, jgh::kSpecial, jgh::kAir })
        for (int ov : opp) {
            uint8_t f[jgh::kFeats]; for (int i = 0; i < jgh::kFeats; i++) f[i] = jgh::kU;
            f[jgh::fD] = kD[jgd::clampi(sit->band, 0, jgd::kBands - 1)]; f[jgh::fS] = (uint8_t)sv; f[jgh::fO] = (uint8_t)ov;
            const jgt::Think t = jgw::tuned_think(g_pghost, house, nullptr, f, lv);
            if (t.ok && (!best.ok || t.level < best.level || (t.level == best.level && t.total > best.total))) { best = t; std::memcpy(bf, f, sizeof bf); }
        }
    std::string w = jgd::band_name(sit->band);
    if (sit->your_state != jgd::kStateAny) { std::string st = jgd::state_name(sit->your_state); st[0] = char(st[0] + 32); w += ", you are " + st; }
    o.situation = w + ".";
    if (!best.ok) { o.plain = o.edited = best; return o; }
    o.plain = best;
    o.edited = jgw::tuned_think(g_pghost, house, g_tune.on ? &g_tune : nullptr, bf, lv);
    return o;
}
// ---- the real jgw::Host (lane 5's Workshop model asks it everything) ----
struct HostImpl final : jgw::Host {
    const jgh::Ghost* ghost() override { ensure_profile(); return g_pghost_ok ? &g_pghost : nullptr; }
    bool own_ghost() override { return own_now(); }
    bool in_match() override { return g_flow.live(); }
    jgp::Profile& profile() override { ensure_profile(); return g_prof; }
    void profile_changed() override { cc_profile_changed(); }
    const jga::Result& advice() override { return advice_now(); }
    void start_drill(const jgd::DrillSpec& d) override { cc_start_drill(d); }
    void ask_restart(const char* why) override { cc_ask_restart(why); }
    jgh::Likeness likeness_now() override { return cc_likeness(); }
    PreviewOut preview(const jgd::DrillSpec* situation) override { return cc_preview(situation); }
    int level() override { return level_now(); }
    const jgh::Ghost* house() override { return cc_house(); }
    const jgs::StatsFile* stats() override { read_stats(); return g_sf_newer ? nullptr : &g_sf; }
    bool setup_done() override { read_progress(); return has_line(kSetupDone); }
    void mark_setup_done() override { read_progress(); if (!has_line(kSetupDone)) { g_prog.other.push_back(kSetupDone); save_progress(); } }
    std::string player_tag() override { return tag_of_player(); }
    bool recording_on() override { read_consent(); return g_consent.on(); }
    void set_recording(bool on) override { read_consent(); if (g_consent.on() == on) return; g_consent = jgt::Consent(on); save_record(on); g_gen++; }
    void fight_normal() override   // the guided setup's last step: "Fight it once at Normal" (the 3-press flow's Start)
    {
        std::string w; if (!usable(&w) || g_flow.live() || g_flow.pending() || post_match()) return;
        ensure_list(); if (!picked() || !picked()->ok) return;
        g_flow.set_next(jgt::kDefaultLevel); cc_level(jgt::kDefaultLevel);
        int was = -1;
        if (set_time(jgt::kStandardTime, &was)) { g_time_was = was; g_go = g_flow.start(); say("guided setup: Start Ghost Match at Normal (the game's Restart is asked)"); }
    }
    int rebuild(jgb::Progress** pr) override;                                             // Rebuild my ghost (below)
    std::vector<jgp::RecInfo> recordings() override;
    int can_rebuild() override;
    bool rebuild_done(Rebuilt* out) override;
};
HostImpl g_host;
jgw::Model& model() { static jgw::Model m(&g_host); return m; }
int cc_nadv() { return (int)std::min<size_t>(3, advice_now().top.size()); }
void cc_arm_tune(const jgh::Tune** t)
{
    ensure_profile();
    if (g_prof_path.empty()) { *t = nullptr; return; }
    if (g_tune_level != g_flow.next_level()) compile_tune(g_flow.next_level());
    g_tune_pending = false; g_push_why = nullptr;
    *t = g_tune.on ? &g_tune : nullptr;
}
void cc_off() { g_cc_req = false; g_drill_cc = false; g_tune_pending = false; }

// ---- REBUILD MY GHOST (see the header). All on the pad-read thread except the builder itself (jgb::Job's thread, which touches only its
// own copies and its Progress). ----
std::unique_ptr<jgb::Job> g_rb_job;     // the last rebuild (kept until the next one: the Model reads its Progress)
bool g_rb_handled = true;               // its end is dealt with (the file swapped in, or the old one kept)
std::string g_rb_path;                  // the ghost file being rebuilt
jgh::Ghost g_rb_old;                    // the ghost before (for "how much it changed")
jgp::Profile g_rb_prof; std::string g_rb_prof_id;   // the player's edits and their id before (kept when the new file has another id)
uint32_t g_rb_online = 0;               // the online (_net) matches handed to the builder
std::string g_rb_stop;                  // why it was cancelled by us ("" none)
jgw::Host::Rebuilt g_rb_out; bool g_rb_out_ready = false;
// the recordings on this PC (*.csv in run\ghost_rec; a file still being written, .csv.part, is not one)
std::vector<std::string> rec_files()
{
    std::vector<std::string> v;
#ifdef _WIN32
    const std::string d = rec_dir();
    if (d.empty()) return v;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((d + "\\*.csv").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return v;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::string nm = fd.cFileName;
        if (nm.size() < 5 || nm.compare(nm.size() - 4, 4, ".csv") != 0) continue;
        v.push_back(d + "\\" + nm);
        if (v.size() >= 4096) break;   // bounded (the header scan reads a little of each)
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#endif
    return v;
}
// the old file's idnt (format 2): its ghost version, id and creator, so the rebuilt ghost keeps its identity (version + 1, parent = the
// old body SHA-256). false: no idnt (a format 1 ghost gets a new id; its edits are carried over below).
bool old_idnt(const std::vector<uint8_t>& d, int* ver, std::string* id, std::string* creator)
{
    if (d.size() < (size_t)jgh::kHeader + 4 || std::memcmp(d.data(), "JGHOST\r\n", 8)) return false;
    const uint8_t* b = d.data() + jgh::kHeader; const size_t body = d.size() - jgh::kHeader;
    const uint32_t cnt = jgh::rd16(b);
    if (cnt > jgh::kMaxSections || 4 + 12ull * cnt > body) return false;
    for (uint32_t i = 0; i < cnt; i++) {
        const uint8_t* e = b + 4 + 12 * i;
        const uint32_t t = jgh::rd32(e), off = jgh::rd32(e + 4), sz = jgh::rd32(e + 8);
        if (t != jgh::tag("idnt") || sz < 60 || (uint64_t)off + sz > body) continue;
        const uint8_t* x = b + off;
        bool any = false; for (int j = 0; j < 16; j++) any |= x[4 + j] != 0;
        if (!any) return false;
        *ver = jgh::rd16(x + 2); *id = jgp::hex_of(x + 4, 16);
        bool cre = false; for (int j = 0; j < 8; j++) cre |= x[52 + j] != 0;
        *creator = cre ? jgp::hex_of(x + 52, 8) : std::string();
        return true;
    }
    return false;
}
int cc_can_rebuild()
{
    std::string w;
    if (!jsp_tr_active() || !usable(&w)) return 0;   // offline, 1 Player Training only (the online gate stays: jsp_ghost_ws is nullptr then)
    ensure_profile();
    if (!g_pghost_ok || !own_now()) return 0;         // the player's own ghost only
    if (g_flow.live() && !post_match()) return 2;     // shown locked: the ghost is playing this match
    return 1;
}
std::vector<jgp::RecInfo> cc_recordings() { return jgp::scan_headers(rec_files()); }
int cc_rebuild(jgb::Progress** pr)
{
    if (pr) *pr = nullptr;
    if (g_rb_job && (!g_rb_handled || g_rb_job->running())) return jgw::kRbBusy;
    const int can = cc_can_rebuild();
    if (can == 0) return own_now() ? jgw::kRbNotNow : jgw::kRbNoGhost;
    if (can == 2 || !g_menu_up) return jgw::kRbNotNow;   // only from the pause menu (the game is paused), never during a ghost match
    const int ch = (int)g_pghost.character;
    const std::vector<jgp::RecInfo> mine = jgw::own_recs(cc_recordings(), ch, tag_of_player());
    if ((int)mine.size() < jgt::kRebuildMin) return jgw::kRbTooFew;
    std::vector<uint8_t> old;
    if (FILE* f = std::fopen(g_prof_path.c_str(), "rb")) { old.resize(jgh::kMaxFile + 1); old.resize(std::fread(old.data(), 1, old.size(), f)); std::fclose(f); }
    jgb::Options o;
    o.alias = g_pghost.alias;   // the header alias stays: it is how this ghost is known as the player's own (own_now: alias == tag)
    o.level = g_pghost.level >= 1 && g_pghost.level <= 4 ? g_pghost.level : 4;
    o.format = 2; o.in_game = true;   // never "sharing agreed" or "credit by alias": a rebuild asks for neither (nothing is uploaded)
    int ver = 0; std::string id, cre;
    if (old_idnt(old, &ver, &id, &cre) && ver >= 1 && ver < 65535) { o.ghost_id = id; o.ghost_version = ver + 1; o.parent = jgp::hex_of(g_pghost.sha, 32); o.creator = cre; }
    jgp::Profile p = g_prof; p.name.clear();   // the builder takes a profile name as the alias: kept off so the alias above stays
    jgp::Selection sel; sel.character = ch;
    g_rb_online = 0; for (const jgp::RecInfo& r : mine) if (r.online) g_rb_online++;
    g_rb_old = g_pghost; g_rb_path = g_prof_path; g_rb_prof = g_prof; g_rb_prof_id = g_prof_id; g_rb_stop.clear();
    const std::string out = g_rb_path + ".new";
    std::remove(out.c_str());
    g_rb_job = std::make_unique<jgb::Job>();
    if (!g_rb_job->start(mine, sel, p, ch, out, o)) { g_rb_job.reset(); return jgw::kRbFailed; }
    g_rb_handled = false; g_rb_out_ready = false;
    char b[64]; std::snprintf(b, sizeof b, "%zu (%u online)", mine.size(), g_rb_online);
    say("Rebuild my ghost: started from the player's own side of %s recordings", b);
    *pr = &g_rb_job->progress();
    return jgw::kRbStarted;
}
// the ghost list read again (a header changed) with the same ghost picked, then its profile
void reload_picked(const std::string& path)
{
    g_list_char = -2; ensure_list();
    for (size_t i = 0; i < g_list.size(); i++) if (g_list[i].ok && g_list[i].e.path == path) g_pick = (int)i;
    g_prof_path.clear(); ensure_profile();
}
bool move_over(const std::string& from, const std::string& to)
{
#ifdef _WIN32
    return MoveFileExA(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return std::rename(from.c_str(), to.c_str()) == 0;
#endif
}
// the builder ended: the new ghost in (the old one kept as <ghost>.old), read again, the edits kept, the driver re-armed; or the old one
// left exactly as it was. Pad-read thread only (jsp_gt_tick, or the Model asking through rebuild_done on the same thread).
void cc_rebuild_finish()
{
    if (!g_rb_job || g_rb_handled || g_rb_job->running()) return;
    g_rb_job->join();
    g_rb_handled = true;
    const jgb::BuildResult r = g_rb_job->result();
    jgw::Host::Rebuilt out; out.online = std::min<uint32_t>(g_rb_online, r.matches); out.before = g_rb_old.matches;
    const std::string nw = g_rb_path + ".new", bak = g_rb_path + ".old";
    const bool cancelled = g_rb_job->progress().cancel.load();   // a cancel that came after the build finished still keeps the old ghost
    if (!r.ok || cancelled) {
        std::remove(nw.c_str());
        out.cancelled = cancelled;
        out.why = out.cancelled ? g_rb_stop : r.why;
        say("Rebuild my ghost: %s; the old ghost is kept", out.cancelled ? "stopped" : "not rebuilt", "");
        if (!out.cancelled) say("Rebuild my ghost: the builder said: %s", r.why.c_str());
    } else if (!move_over(g_rb_path, bak)) {
        std::remove(nw.c_str()); out.why = "the old ghost file could not be set aside";
        say("Rebuild my ghost: %s; the old ghost is kept", out.why.c_str());
    } else if (!move_over(nw, g_rb_path)) {
        move_over(bak, g_rb_path); std::remove(nw.c_str()); out.why = "the new ghost file could not be put in place";
        say("Rebuild my ghost: %s; the old ghost is kept", out.why.c_str());
    } else {
        // read again: the ghost list (its header changed), the ghost, its profile id (the idnt id when kept, else a new one)
        reload_picked(g_rb_path);
        if (!g_pghost_ok || g_prof_path != g_rb_path) {   // the new file does not load: the old one goes back
            move_over(bak, g_rb_path); reload_picked(g_rb_path);
            out.why = "the new ghost file could not be read";
            say("Rebuild my ghost: %s; the old ghost is back", out.why.c_str());
        } else {
            if (g_prof_id != g_rb_prof_id) {   // a new id (a format 1 ghost): the player's edits move to it unless it already has some
                std::string t;
                if (!read_text(tune_path(), &t, 256u << 10)) { g_prof = g_rb_prof; save_profile(); compile_tune(level_now()); }
            }
            out.ok = true; out.matches = r.matches; out.coverage = r.coverage; out.cpu_fill = r.cpu_fill;
            out.changed = jgw::ghost_change(g_rb_old, g_pghost);
            g_adv_dirty = true; g_like_gen++; g_gen++;
            // the driver holds the old ghost: armed again with the new file (it plays from the next fight; lane 2 swaps it in there)
            if (g_armed_path == g_rb_path && (g_flow.armed() || g_flow.live() || g_flow.drill())) arm_driver("the rebuilt ghost");
            char b[96]; std::snprintf(b, sizeof b, "%u matches (%u online), %.0f%% of its choices new", r.matches, out.online, out.changed < 0 ? 0.0 : 100 * out.changed);
            say("Rebuild my ghost: done: %s; the old one is kept as .old", b);
        }
    }
    g_rb_out = out; g_rb_out_ready = true;
}
// every pad read: a rebuild only runs while the pause menu is up in offline Training; then its end is dealt with and the Model told
void cc_rebuild_tick()
{
    if (!g_rb_job) return;
    if (g_rb_job->running() && !g_rb_job->progress().cancel.load()) {
        std::string w;
        const char* why = !jsp_tr_active() ? "Training was left" : !usable(&w) ? "an online or 2 Players session began" : !g_menu_up ? "the pause menu closed" : nullptr;
        if (why) { g_rb_stop = std::string("stopped: ") + why; g_rb_job->cancel(); say("Rebuild my ghost: cancelled (%s)", why); }
    }
    cc_rebuild_finish();
    if (g_rb_out_ready || model().rebuilding()) model().poll();
    if (!g_menu_up && model().active() && !model().rebuilding()) model().close();   // a result nobody can see now: the log has it
}
int HostImpl::rebuild(jgb::Progress** pr) { return cc_rebuild(pr); }
std::vector<jgp::RecInfo> HostImpl::recordings() { return cc_recordings(); }
int HostImpl::can_rebuild() { return cc_can_rebuild(); }
bool HostImpl::rebuild_done(Rebuilt* o)
{
    cc_rebuild_finish();
    if (!g_rb_out_ready) return false;
    if (o) *o = g_rb_out;
    g_rb_out_ready = false;
    return true;
}
// the Model's own row of a type (the Simple page's Style row): G_STYLE forwards its keys there, so both rows share one rule (the 60 % floor)
int model_row(int type) { jgw::Model& m = model(); m.refresh(); for (int r = 0; r < m.rows(); r++) if (m.row_type(r) == type) return r; return -1; }
#endif  // JSP_GT_CC
}  // namespace

/* ---- jsp_game.cpp ---- */
// GT1: every indirect call of the game in Training (jsp_game.cpp training_icall): the fight's time rule object is its update's r3
extern "C" void jsp_gt_icall(uint32_t target, const uint64_t* gpr)
{
    reward_guard_icall(target);
    if (target == 0x00085CECu && test_lowhp()) {   // TEST ONLY (JSP_GT_TEST_LOWHP): the fighters' health objects (class 0x00875198)
        const uint32_t o = (uint32_t)gpr[3];
        if (plausible(o) && vm_read32(o) == 0x00875198u) {
            const int n = g_nhealth.load();
            bool have = false; for (int i = 0; i < n && i < 8; i++) if (g_health[i] == o) have = true;
            if (!have) { const int k = n < 8 ? n : 0; g_health[k] = o; g_nhealth.store(k + 1);
                         static unsigned said = 0; if (said++ < 4) { std::printf("[ghostgt] TEST JSP_GT_TEST_LOWHP: health object %08X (hp %d of %d)\n", o, (int)vm_read32(o + 0x90), (int)vm_read32(o + 0x98)); std::fflush(stdout); } }   // full: start the list again (a restart's new objects)
        }
        return;
    }
    if (target != jgt::kRuleUpdate) return;
    const uint32_t o = (uint32_t)gpr[3];
    if (o != g_rule.load(std::memory_order_relaxed) && plausible(o) && vm_read32(o) == jgt::kRuleVt) g_rule.store(o);
}
// 1: this fight is a ghost match: Training's practice rules are off (jsp_game.cpp training_practice_rules, feat_training_opts.cpp)
extern "C" int jsp_gt_match(void) { return g_flow.live() ? 1 : 0; }
// the time limit Stage Select is to lock (0 Training's Unlimited, 300 a ghost match)
extern "C" int jsp_gt_stage_time(void) { return g_flow.next_time(); }
// Character Select's COM row: may the opponent (slot 2) be a ghost? (offline, 1 Player, an installed ghost of that fighter)
extern "C" int jsp_gt_cs_can(void)
{
    std::string w; if (!usable(&w)) return 0;
    ensure_list();
    for (const Item& i : g_list) if (i.ok) return 1;
    return 0;
}
extern "C" int jsp_gt_cs_on(void) { return g_flow.armed() ? 1 : 0; }
extern "C" void jsp_gt_cs_set(int on)
{
    if (on) {
        ensure_list();
        if (!picked() || !picked()->ok) for (size_t i = 0; i < g_list.size(); i++) if (g_list[i].ok) { g_pick = (int)i; break; }
        if (!arm_driver("Character Select")) return;
        g_flow.cs_arm(true); g_gen++;
    } else if (g_flow.armed()) { g_flow.cs_arm(false); if (!g_flow.live()) jsp_ghost_gt_disarm("Character Select"); g_gen++; }
}

// SGM: a Restart request's Yes, committed: from the seen Yes (jsp_gt_pad: Cross on the box's Yes, before the game runs its Restart), the
// pause list back on row 0 (jsp_ghost_menu_opened: the game's after-Yes list), or the old guess (the pause away kYesMs). seen: the Yes was
// seen (no guess: never undone for want of a reload, only by the pause list coming back on the Restart row).
void fighters_snap(jgt::FighterSnap* s)
{
    *s = jgt::FighterSnap();
    uint32_t h[4], pl[4]; int sl[4], tm[4];
    const int n = jsp_tr_fighters(h, pl, sl, tm, 4);
    for (int i = 0; i < n && i < 4; i++) {
        if (!plausible(h[i]) || vm_read32(h[i]) != 0x00875198u || !plausible(pl[i])) return;
        s->hp[i] = (int32_t)vm_read32(h[i] + 0x90); s->mx[i] = (int32_t)vm_read32(h[i] + 0x98);
        const uint32_t xw = vm_read32(pl[i] + 0x10), zw = vm_read32(pl[i] + 0x18);
        std::memcpy(&s->x[i], &xw, 4); std::memcpy(&s->z[i], &zw, 4);
    }
    s->n = n < 4 ? n : 4;
}
std::string snap_text(const jgt::FighterSnap& s)
{
    std::string t; char b[96];
    for (int i = 0; i < s.n; i++) { std::snprintf(b, sizeof b, "%s[%d] hp %d/%d at %.2f %.2f", i ? ", " : "", i, (int)s.hp[i], (int)s.mx[i], s.x[i], s.z[i]); t += b; }
    return t.empty() ? std::string("no fighters found") : t;
}
jgt::FighterSnap g_snap_yes;          // the fighters at the seen Yes
jgt::FighterSnap g_snap_run;          // the fighters on the last running tick (the pause holds them so: the Yes falls back on it when the
                                      // fighters cannot be found under the pause)
void snap_at_yes() { fighters_snap(&g_snap_yes); if (g_snap_yes.n <= 0) g_snap_yes = g_snap_run; }
bool g_commit_seen = false;           // the last commit came from a seen Yes
int g_snap_check = 0;                 // 1: compare with the first running tick after the pause; 2: log again 1 s later
unsigned long long g_snap_log_at = 0;
void commit_now(unsigned long long now, bool seen, const char* how)
{
    g_commit_seen = seen;
    say("the game's Yes (%s)", how);
#if JSP_GT_CC
    if (g_cc_req && !g_flow.pending()) {   // our restart for the edits happened: a fresh match with them
        g_cc_req = false; g_time_was = -1;
        g_run_match = false; g_counted = false; log_reset();
        g_commit_at = now; g_commit_req = 0; g_commit_level = g_flow.level(); g_rwatch.begin(now);
        push_tune("the match restarted with your edits"); push_tune_now();
        jsp_ghost_gt_begin();
        say("the match restarts with your ghost edits");
        return;
    }
#endif
    if (!g_flow.pending()) return;
    const int req = g_flow.pending(); g_prev_level = g_flow.level();
    g_flow.commit(); g_time_was = -1;
    g_run_match = false; g_counted = false; log_reset();   // GT1: a restart is not a match end (no win / loss, no panel); the new fight logs afresh
    g_commit_at = now; g_commit_req = req; g_commit_level = g_prev_level;   // review S6: confirmed by the fighters' reset or a reload (checked in the tick)
    g_rwatch.begin(now);
    if (req == jgt::kReqStart) { if (arm_driver("Start Ghost Match")) jsp_ghost_gt_begin(); else all_off("the ghost could not be loaded"); }
    else if (req == jgt::kReqLevel) {
        jsp_ghost_gt_level(g_flow.level());
#if JSP_GT_CC
        cc_level(g_flow.level()); if (g_tune_pending) push_tune("the match restarted"); push_tune_now();
#endif
        jsp_ghost_gt_begin(); }
    else if (req == jgt::kReqBack) jsp_ghost_gt_disarm("Back to Training");
    else if (req == jgt::kReqDrill) {   // GT1: "Practice this": practice rules, the ghost plays on, the fighters put at the spot
        const jgt::Drill d = jgt::drill_of(g_drill_report);
        int place = d.place; std::string text = d.text;
#if JSP_GT_CC
        if (g_drill_cc) { place = jgd::place_kind(g_drill_spec.band); text = jgd::words(g_drill_spec); }   // the drill an Advice line asked for
#endif
        if (arm_driver("Practice this")) { jsp_ghost_gt_begin(); g_place_kind = place; g_place_at = now + 1500; say("drill: %s", text.c_str()); }
        else all_off("the ghost could not be loaded");
    }
    say(req == jgt::kReqBack ? "the match restarts with the practice rules" : req == jgt::kReqDrill ? "the fight restarts as a drill (practice rules)"
                             : "the match restarts as a ghost match");
}
// review S6: a committed Yes taken back (no Restart seen after a guess, or the pause list back on the Restart row after a seen Yes)
void commit_undo(const char* why)
{
    g_commit_at = 0; g_rwatch.stop(); g_snap_check = 0;
    say("%s: the request is undone (the fight goes on as it was)", why);
    if (g_commit_req == jgt::kReqStart || g_commit_req == jgt::kReqDrill) all_off("no restart seen");
    else if (g_commit_req == jgt::kReqLevel) { jsp_ghost_gt_level(g_commit_level); g_flow.set_next(g_commit_level);
#if JSP_GT_CC
        cc_level(g_commit_level);
#endif
    }
}

// Once per port-0 pad read (jsp_game.cpp game_pad_filter): the rules, the requests, the offline gate.
extern "C" void jsp_gt_tick(void)
{
    {   // review blocker: the save update wrapped once (the first tick is at the title, after the boot installers)
        static bool hooked = false;
        if (!hooked) { hooked = true;
            if (!jsp_hook_chain::install<save_fn_t>(0x0014E898u, save_update_gt, &g_orig_save_update)) say("WARNING: the save update could not be wrapped: rewards are only undone in the live save");
            else say("the save update is wrapped (ghost matches write no rewards)"); }
    }
#if JSP_GT_CC
    cc_rebuild_tick();   // Rebuild my ghost: cancelled when the pause closes or Training is left; its end dealt with here (pad-read thread)
#endif
    static bool fight_prev = false;
    static unsigned long long gone_at = 0;   // since when the pause has been away while a request waits for the game's answer
    if (!jsp_training_active()) {   // Training left: everything back
        if (g_flow.armed() || g_flow.live() || g_flow.pending()) all_off("Training was left");
        if (g_rules.active()) state_set(g_rules.leave());
        restore_time("Training was left");
        reward_guard_icall(0xFFFFFFFFu); reward_guard_off("Training was left");
        g_list_char = -2; fight_prev = false;
        return;
    }
    std::string why;
    if (!usable(&why) && (g_flow.armed() || g_flow.live() || g_flow.pending())) all_off(why.c_str());
#if JSP_GT_CC
    push_tune_now();   // ghost edits queued by the menu or the Workshop: handed to the Policy here, on the pad-read thread (lane 2's rule)
    const bool pend = g_flow.pending() || g_cc_req;
#else
    const bool pend = g_flow.pending() != 0;
#endif
    const bool fight = jsp_tr_fight() != 0, paused = jsp_tr_paused() != 0;
    if (fight && !fight_prev) {   // a fight opened (from Stage Select or the game's Fight again)
        g_flow.fight_open();
        if (g_flow.live()) { char b[16]; std::snprintf(b, sizeof b, "%d", g_flow.level()); say("a ghost match begins (standard rules, level %s)", b); }
    }
    fight_prev = fight;
    // the game's Yes: the pause is over for good. FIX (run g2): its pause info blinks to "no pause" for a moment while the Yes / No box
    // comes up, which counted as a Yes; now the pause must stay away kYesMs (a No brings the pause list back: jsp_ghost_menu_opened).
    constexpr unsigned long long kYesMs = 400;
    const unsigned long long now = GetTickCount64();
    if (!pend || paused) { gone_at = 0; if (!g_commit_at) g_rwatch.stop(); }
    else if (!gone_at) { gone_at = now; if (!g_commit_at) g_rwatch.begin(now); }   // the reload watch starts when the pause goes
    g_rwatch.see(now, fight, paused);
    if (g_yes_seen && !pend) g_yes_seen = false;
    { static unsigned k = 0; if (fight && !paused && (k++ & 3) == 0) fighters_snap(&g_snap_run); }   // SGM: the fighters as they run
    if (pend && (g_yes_seen || (gone_at && now - gone_at >= kYesMs))) {   // the Restart happens (the seen Yes, or the old guess)
        const bool seen = g_yes_seen; g_yes_seen = false;
        commit_now(now, seen, seen ? "Cross on Yes, seen" : "guessed: the pause stayed away 400 ms");
    }
    // SGM: the Restart's proof is the fighters (it resets them in place, no reload): the first running tick after a seen Yes against the
    // snapshot at the Yes (before the LOWHP test cap below), and one log line 1 s later
    if (g_snap_check && g_commit_at && fight && !paused && (g_snap_check == 1 || now >= g_snap_log_at)) {
        jgt::FighterSnap n; fighters_snap(&n);
        const bool reset = jgt::fight_reset(g_snap_yes, n);
        say(g_snap_check == 1 ? "fighters first after the Yes: %s (at the Yes: %s)" : "fighters 1 s after the Yes: %s (at the Yes: %s)", snap_text(n).c_str(), snap_text(g_snap_yes).c_str());
        if (reset) { g_commit_at = 0; g_rwatch.stop(); g_snap_check = 0; say("the game's Restart confirmed (the fighters were reset)"); }
        else if (g_snap_check == 1) { g_snap_check = 2; g_snap_log_at = now + 1000; }
        else g_snap_check = 0;
    }
    if (!g_commit_at) g_snap_check = 0;
    // the rules: saved and turned off for a ghost match, put back as they were after it
    if (g_flow.live()) {
        const jgt::TrainState want = g_rules.enter(state_now(), g_flow.level());
        if (!(state_now() == want)) state_set(want);
        // CPU: Fight, never the dummy (ghost-p2: the ghost rides the CPU slot's AI driver, which a Stand dummy's pad on driver 1 never calls)
        if (const int k = jsp_tr_undummy()) { char b[16]; std::snprintf(b, sizeof b, "%d", k); say("the dummy's pad back on the CPU driver (%s)", b); }
    } else if (g_flow.drill()) {   // GT1: a drill keeps the player's practice settings, but the CPU slot fights so the ghost can play it
        const jgt::TrainState want = g_rules.enter_drill(state_now(), g_flow.level());
        if (!(state_now() == want)) state_set(want);
        if (const int k = jsp_tr_undummy()) { char b[16]; std::snprintf(b, sizeof b, "%d", k); say("the dummy's pad back on the CPU driver (%s)", b); }
        if (g_place_kind && fight && !paused && now >= g_place_at && jsp_ghost_gt_live()) {
            char b[16]; std::snprintf(b, sizeof b, "%d", g_place_kind); say("drill: the fighters are placed (kind %s)", b);
            train_opt_reset(g_place_kind); g_place_kind = 0;
        }
    } else if (g_rules.active()) {   // every way out of a ghost match or drill: the settings, and the dummy's pads (review G2)
        state_set(g_rules.leave());
        const int k = jsp_tr_redummy(); char b[16]; std::snprintf(b, sizeof b, "%d", k);
        say("practice settings put back (dummy pads back on their driver: %s)", b);
    }
    if (!g_flow.live() && !g_flow.armed() && !g_flow.pending()) restore_time("ghost mode is off");
    // GT1: the fight's own timer: 300 s in a ghost match, Unlimited again in practice (only a timer this file changed is put back)
    timer_step(fight, g_flow.live() ? test_time() : 0);
    {   // review G4: a ghost match is never silently unlimited. When the fight's time rule was not seen (so not set), a clock of our own runs
        // over the unpaused fight: one log line after 10 s, and at the limit the match ends by health share (counted as a time-up, the ghost
        // lets go, practice rules come back).
        static unsigned long long fb_ms = 0, fb_last = 0; static bool fb_warned = false;
        if (!g_flow.live() || g_flow.pending()) { fb_ms = 0; fb_last = 0; fb_warned = false; }
        else if (fight && !paused && jsp_ghost_gt_live() && !g_tfix.ours()) {
            if (fb_last) fb_ms += now - fb_last < 1000 ? now - fb_last : 0;
            fb_last = now;
            if (fb_ms > 10000 && !fb_warned) { fb_warned = true; char b[16]; std::snprintf(b, sizeof b, "%d", test_time());
                say("WARNING: the fight's time rule was not found: the fallback clock ends this match at %s s by health share", b); }
            if (fb_ms >= (unsigned long long)test_time() * 1000ull) { say("time up by the fallback clock"); g_end_state = 3; all_off("time up (fallback clock)"); fb_ms = 0; }
        } else fb_last = 0;
    }
    test_lowhp_step(g_flow.live() && fight && !paused && jsp_ghost_gt_live());
    // GT1: no rewards for a ghost match: guarded from its fight until a practice fight is up again (the Results screen in between)
    if (g_flow.live() && fight) reward_guard_on();
    else if (fight && !g_flow.live() && !g_flow.pending()) reward_guard_off("a practice fight");
    reward_guard_icall(0xFFFFFFFFu);   // once a tick: the whole copy (titles, cards) compared, not only the J-Points words
    if (!fight) g_nhealth = 0;
    // the match's end: the local win / loss count (no J-Points or records)
    const bool live = jsp_ghost_gt_live() != 0;
    // FIX (run g12): the fight HUD blinks away for a moment on a restart's reload; a match counts only after its fight was up 5 s, and the
    // HUD counts as gone only after 3 s away
    static unsigned long long up_since = 0, down_since = 0;
    if (fight) { if (!up_since) up_since = now; down_since = 0; } else { if (!down_since) down_since = now; if (now - down_since > 1500) up_since = 0; }
    const bool fight_steady = fight && up_since && now - up_since >= 5000;
    if (g_commit_at && (g_rwatch.reloaded || (!fight && !paused))) { g_commit_at = 0; g_rwatch.stop(); say("the game's Restart confirmed (the fight reloads)"); }
    else if (g_commit_at && g_rwatch.undo_due(now)) {
        if (g_commit_seen) {   // SGM: a seen Yes is no guess: the ghost match goes on (the Restart may have left the fighters where they stood)
            g_commit_at = 0; g_rwatch.stop();
            say("WARNING: no fighter reset or reload seen after the Yes (15 s); the ghost match goes on");
        } else commit_undo("no fight reload after the guessed Yes (the fight ran on 15 s)");   // review S6: the pause closed another way
    }
    if (!g_was_live && live) { g_end_state = -1; log_reset(); g_counted = false; }
    if (live && g_flow.live() && !g_counted) {
        const jgh::Ghost* a = nullptr; const jgh::Ghost* b = nullptr; int32_t vg = -1; int pv = jgh::kU; jgh::Stats st;
        if (jsp_ghost_gt_now(&a, &b, &g_end_me, &g_end_op, &vg, &pv, &st) && a) {
            const int es = jsp_fight_end_state ? jsp_fight_end_state() : -1; if (es > 0) g_end_state = es;
            if (!paused && fight) {   // GT1: the after-match panel's log (where the player took damage, and with what)
                uint8_t f[jgh::kFeats]; jgh::features(*a, g_end_me, g_end_op, g_end_op, vg, pv < 0 ? jgh::kU : pv, f);
                jgh::Action act; const bool have = jsp_ghost_gt_act(&act);
                g_log.tick(f, have ? &act : nullptr, g_end_op.hp);
#if JSP_GT_CC
                stats_tick(*a, f, have ? &act : nullptr);   // lane 1's per-match counts, the same feed
#endif
            }
        }
        if (fight_steady) g_run_match = true;
        static unsigned long long diag_at = 0;   // g13: the panel saw no hits; one line every 20 s to see what it is fed
        if (now - diag_at >= 20000) { diag_at = now;
            std::printf("[ghostgt] panel feed: fight %d paused %d have %d | ghost hp %d/%d player hp %d/%d | runs %u damage %u\n", fight ? 1 : 0, paused ? 1 : 0,
                        g_end_me.ok && g_end_op.ok ? 1 : 0, (int)g_end_me.hp, (int)g_end_me.hp_max, (int)g_end_op.hp, (int)g_end_op.hp_max, g_log.report().runs, g_log.report().damage); std::fflush(stdout); }
    }
    // FIX (run g9b): the end of a ghost match is the round's decision (the result word, or our time rule run out), or the fight HUD going
    // away, or the driver letting go: whichever comes first, counted once
    if (g_run_match && !g_counted && g_end_state <= 0 && rule_time_up()) g_end_state = 3;
    const bool hud_gone = !fight && !paused && down_since && now - down_since >= 3000;
    // a new round after a counted end without our Restart request (the game's own Restart or Fight again from its pause): the HUD went away
    // and is steady again, so the next match is tracked afresh (end word, panel log, rewards copy)
    static bool gone_after_end = false;
    if (g_counted && hud_gone) gone_after_end = true;
    if (g_counted && gone_after_end && fight_steady && g_flow.live()) {
        gone_after_end = false; g_counted = false; g_end_state = -1; log_reset(); cc_new_round(); say("a new ghost match round (the game's own Restart)");
    }
    const bool decided = g_run_match && !g_counted && (g_end_state > 0 || hud_gone || (g_was_live && !live));
    if (g_was_live && !live && !g_run_match && !g_counted) say("the ghost let go of slot 2 (a drill or practice: not counted)");
    if (g_was_live && !live) g_counted = false;
    if (decided) {
        g_run_match = false; g_counted = live;
        g_report = g_log.report(); g_have_report = g_report.have || g_have_report; if (g_report.have) g_gen++;
        say("after-match panel: where you lost: %s", jgt::lost_help(g_report).c_str());
        say("after-match panel: their go-to punish: %s", jgt::goto_help(g_report).c_str());
        const int es = g_end_state > 0 ? g_end_state : (jsp_fight_end_state ? jsp_fight_end_state() : -1);
        { char b[16]; std::snprintf(b, sizeof b, "%d", es); say("the round result word: %s (1 red won, 2 blue won, 3 time up)", b); }
        const int w = jgt::winner_of(g_end_me, g_end_op, es);
        g_last_result = w; g_last_end = es;
        if (w == 1) g_wins++; else if (w == 2) g_losses++;
        if (w && picked() && picked()->ok) { read_progress(); g_prog.add(picked()->e.alias, picked()->e.character, g_flow.level(), w); save_progress(); }
#if JSP_GT_CC
        count_stats(w);   // ghost_stats.txt (owner 13.R.2), then the advice is worked out again from it
#endif
        jgh::Stats st; think_now(&st);
        char b[32]; std::snprintf(b, sizeof b, "%d - %d", g_wins, g_losses);
        say("a ghost match ended: %s (wins - losses this session %s)", w == 1 ? "the player won" : w == 2 ? "the ghost won" : "no winner seen", b);
        say("summary: %s", jgt::summary_line(st, g_flow.level()).c_str());
    }
    g_was_live = live;
    const bool two = jsp_tr_two_players() != 0;
    { static bool last_panel = false; const bool hp = have_panel(); if (hp != last_panel) { last_panel = hp; g_gen++; } }   // the panel rows come and go
    static bool last_drill = false;
    if (g_flow.live() != g_last_match || two != g_last_two || g_flow.drill() != last_drill) { g_last_match = g_flow.live(); g_last_two = two; last_drill = g_flow.drill(); g_gen++; }
}

/* ---- the Training menu's GHOST EXTENSION POINT (feat_training_menu.cpp) ---- */
extern "C" int jsp_ghost_menu_kind(int row);
#if JSP_GT_CC
namespace { bool kind_is_locked(int id) { const std::vector<int> r = rows_now(); for (size_t i = 0; i < r.size(); i++) if (r[i] == id) return jsp_ghost_menu_kind((int)i) == jgt::kLocked; return false; } }
// lane 5 (L.5 glue contract): the Workshop's model for the menu and its painter (nullptr: creative control is not usable now), and the
// extra buttons a ghost row takes (1 Square, 2 Triangle, 4 Select: jgt::row_keys)
extern "C++" jgw::Model* jsp_ghost_ws(void)
{
    std::string w;
    if (!jsp_tr_active() || !usable(&w)) { if (model().active()) model().close(); return nullptr; }
    return &model();
}
extern "C" int jsp_ghost_menu_keys(int row)
{
    const int id = id_of(row);
    if (id != jgt::G_STYLE && !(id >= jgt::G_ADV1 && id <= jgt::G_ADV3)) return 0;
    if (jsp_ghost_menu_kind(row) == jgt::kLocked) return 0;
    return jgt::row_keys(cc_panel(), id);
}
#endif
extern "C" int jsp_ghost_menu_gen(void) { return g_gen; }
extern "C" int jsp_ghost_menu_match(void) { return g_flow.live() ? 1 : 0; }
extern "C" int jsp_ghost_menu_rows(void) { read_consent(); return jsp_tr_active() ? (int)rows_now().size() : 0; }
extern "C" int jsp_ghost_menu_cats(void) { return jgt::cats_for(g_flow.live()); }
extern "C" const char* jsp_ghost_menu_cat_name(int c) { return jgt::cat_name(c); }
extern "C" int jsp_ghost_menu_cat(int row) { return jgt::cat_of(id_of(row), g_flow.live()); }
extern "C" const char* jsp_ghost_menu_label(int row)
{
    const int id = id_of(row);
    if (id == jgt::G_START) {   // GT1: the default ghost's own row, "Fight <alias> (Normal)"
        ensure_list();
        static std::string l;
        if (picked() && picked()->ok) { l = jgt::fight_label(picked()->e.alias, g_flow.next_level()); return l.c_str(); }
    }
    if (id == jgt::G_BACK && g_flow.drill()) return "End drill";
#if JSP_GT_CC
    if (id >= jgt::G_ADV1 && id <= jgt::G_ADV3) { g_val = jgt::adv_label(cc_panel(), id - jgt::G_ADV1); return g_val.c_str(); }
#endif
    return jgt::row_label(id);
}
extern "C" int jsp_ghost_menu_kind(int row)
{
    std::string w;
    const int id = id_of(row);
    if (id == jgt::G_RECORD) return jgt::kValue;   // the recorder has its own offline gate; the row works in 2 Players too
    if (id == jgt::G_ONLINE) { read_consent(); return jgt::online_row(g_consent) ? jgt::kValue : jgt::kLocked; }
    if (id == jgt::G_DELETE) return jgt::kAction;  // files on this PC only
    if (!usable(&w)) return jgt::kLocked;
    if (post_match() && (id == jgt::G_START || id == jgt::G_BACK || id == jgt::G_DRILL)) return jgt::kLocked;
    ensure_list();
#if JSP_GT_CC
    if (id == jgt::G_STYLE) return picked() && picked()->ok ? jgt::kValue : jgt::kLocked;
    if (id == jgt::G_MYGHOST) return picked() && picked()->ok ? jgt::kAction : jgt::kLocked;
    if (id >= jgt::G_ADV1 && id <= jgt::G_ADV3) {
        const jgt::Panel p = cc_panel(); const int i = id - jgt::G_ADV1;
        if (post_match() && jgt::advice_row(p, i) && p.advice[(size_t)i].act == jga::kActDrill && p.advice[(size_t)i].ghost_word.empty()) return jgt::kLocked;
        return jgt::adv_kind(p, i);
    }
#endif
    switch (id) {
    case jgt::G_GHOST: return g_flow.live() ? jgt::kInfo : (g_list.size() > 1 ? jgt::kValue : jgt::kInfo);
    case jgt::G_LEVEL: return jgt::kValue;
    case jgt::G_START: return picked() && picked()->ok ? jgt::kAction : jgt::kLocked;
    case jgt::G_BACK: return jgt::kAction;
    case jgt::G_DRILL: return !g_flow.drill() && jgt::drill_of(panel_report()).ok && picked() && picked()->ok ? jgt::kAction : jgt::kInfo;
    default: return jgt::kInfo;
    }
}
extern "C" const char* jsp_ghost_menu_help(int row)
{
    const int id = id_of(row);
    std::string w;
    if (id == jgt::G_DELETE && g_del.asked()) return "Cross again deletes every fight recording on this PC. Any other button: no.";
    if (id == jgt::G_ONLINE) { read_consent(); return jgt::online_row(g_consent) ? jgt::online_help(g_online) : "Turn on Record my fights first."; }
    if (id == jgt::G_LOST) { g_val = jgt::lost_help(panel_report()); return g_val.c_str(); }
    if (id == jgt::G_GOTO) { g_val = jgt::goto_help(panel_report()); return g_val.c_str(); }
    if (post_match() && (id == jgt::G_DRILL || id == jgt::G_START || id == jgt::G_BACK)) return "After the Results: pick the game's Rematch first, then Practice this from the pause menu.";
#if JSP_GT_CC
    if (id == jgt::G_DRILL && g_flow.drill() && g_drill_cc) { g_val = jgt::tip("Drill: " + jgd::words(g_drill_spec) + " Practice rules. Start Ghost Match fights for real."); return g_val.c_str(); }
    if ((id == jgt::G_STYLE || id == jgt::G_MYGHOST || (id >= jgt::G_ADV1 && id <= jgt::G_ADV3)) && !g_cc_note.empty()) { g_val = jgt::tip(g_cc_note); return g_val.c_str(); }
    if (id == jgt::G_STYLE) {
        const jgt::Panel p = cc_panel();
        g_val = g_tune_pending && g_flow.live() ? std::string("Cross: Restart the match with these changes? (the game asks Yes / No)") : jgt::style_help(p);
        return g_val.c_str();
    }
    if (id == jgt::G_MYGHOST) { g_val = jgt::myghost_help(cc_panel()); return g_val.c_str(); }
    if (id >= jgt::G_ADV1 && id <= jgt::G_ADV3) {
        if (post_match() && kind_is_locked(id)) return "After the Results: pick the game's Rematch first, then the drill from the pause menu.";
        g_val = jgt::adv_help(cc_panel(), id - jgt::G_ADV1); return g_val.c_str();
    }
#endif
    if (id == jgt::G_DRILL) { g_val = jgt::drill_help(panel_report(), g_flow.drill()); return g_val.c_str(); }
    if (id == jgt::G_BACK && g_flow.drill()) return "Ends the drill: practice with your own settings, no ghost.";
    if (id != jgt::G_RECORD && id != jgt::G_DELETE && !usable(&w)) { g_val = w == "Offline only" ? "Ghost matches are offline only: an online or rollback session is on." : "Ghost matches are for 1 Player Training."; return g_val.c_str(); }
    if (id == jgt::G_RECORD) {
        read_consent();
        if (!g_consent.on()) return g_consent.help();
        char nm[64] = {}; jsp_setting_get("JSP_GHOST_NAME_P1", nm, sizeof nm);   // recorder v2's player tag (cleaned the same way there)
        g_val = jgt::record_name_help(nm[0] ? jgr::clean_name(nm) : std::string()); return g_val.c_str();
    }
    if (id == jgt::G_LEVEL) {
        if (g_flow.live() && g_flow.next_level() != g_flow.level()) { g_val = std::string("Cross: Restart the match at ") + jgt::level_name(g_flow.next_level()) + "? (the game asks Yes / No)"; return g_val.c_str(); }
        return jgt::level_help(g_flow.next_level());
    }
    if (id == jgt::G_GHOST) {
        ensure_list();
        const Item* it = picked();
        if (!it) return "No ghost for this fighter yet. Put .jghost files in the ghosts folder beside the game.";
        if (!it->ok) { g_val = it->e.alias + ": " + it->why + ". This file cannot be used."; return g_val.c_str(); }
        char b[200]; std::snprintf(b, sizeof b, "Style: %s. From %u matches%s. Plays 1 on 1, real KOs, timer on.", jgt::tags_text(it->e.tags).c_str(),
                                   it->e.matches, it->e.house ? " (a house ghost)" : "");
        g_val = b; return g_val.c_str();
    }
    if (id == jgt::G_START) {   // GT1: the one-card explainer the first time, then the short line
        read_progress();
        if (!jgt::explainer_seen(g_prog)) { g_explain_shown = true; g_val = std::string(jgt::kExplain[0]) + " " + jgt::kExplain[2]; return g_val.c_str(); }
    }
    if (id >= jgt::G_THINK1 && id <= jgt::G_SURE) {
        const jgt::Think t = think_now(nullptr);
        g_val = t.ok || t.f[jgh::fD] != jgh::kU ? jgt::situation_words(t) : std::string("Nothing to read yet: the match has not started.");
        if (id == jgt::G_SURE) g_val = std::string(jgt::row_help(id)) + " " + g_val;
        return g_val.c_str();
    }
    return jgt::row_help(id);
}
extern "C" const char* jsp_ghost_menu_value(int row)
{
    const int id = id_of(row);
    std::string w;
    if (id != jgt::G_RECORD && id != jgt::G_ONLINE && id != jgt::G_DELETE && !usable(&w)) { g_val = w; return g_val.c_str(); }
    ensure_list();
    jgh::Stats st; jgt::Think t;
    if (id >= jgt::G_THINK1) t = think_now(&st);
    switch (id) {
    case jgt::G_GHOST: { const Item* it = picked(); if (!it) g_val = "No ghost yet"; else { g_val = it->e.alias.substr(0, 16); if (!it->ok) g_val += ": " + it->why; } break; }
    case jgt::G_LEVEL: g_val = jgt::level_name(g_flow.next_level()); if (g_flow.live() && g_flow.next_level() != g_flow.level()) g_val += "?"; break;
    case jgt::G_START: g_val = "Start"; break;
    case jgt::G_BACK: g_val = g_flow.drill() ? "End" : "Restart"; break;
    case jgt::G_LOST: g_val = jgt::lost_value(panel_report()); break;
    case jgt::G_GOTO: g_val = jgt::goto_value(panel_report()); break;
    case jgt::G_DRILL: g_val = jgt::drill_value(panel_report(), g_flow.drill()); break;
#if JSP_GT_CC
    case jgt::G_STYLE: g_val = jgt::style_value(cc_panel()); if (g_tune_pending && g_flow.live()) g_val += "?"; break;
    case jgt::G_MYGHOST: g_val = "Open"; break;
    case jgt::G_ADV1: case jgt::G_ADV2: case jgt::G_ADV3: g_val = jgt::adv_value(cc_panel(), id - jgt::G_ADV1); break;
#endif
    case jgt::G_RECORD: read_consent(); g_val = g_consent.value(); break;
    case jgt::G_ONLINE: read_consent(); g_val = jgt::online_row(g_consent) ? g_online.value() : "Off"; break;
    case jgt::G_THINK1: case jgt::G_THINK2: case jgt::G_THINK3: g_val = jgt::reply_value(t, id - jgt::G_THINK1); break;
    case jgt::G_SURE: g_val = jgt::confidence_value(t); break;
    case jgt::G_PLAYED: g_val = jgt::summary_played(st); break;
    case jgt::G_HOUSE: g_val = jgt::summary_house(st); break;
    case jgt::G_CPU: g_val = jgt::summary_cpu(st); break;
    case jgt::G_PUNISH: g_val = jgt::summary_punished(st); break;
    // no G_WINS / G_VS: the owner 2026-11-30 wants no win / loss shown (ghost_progress.txt still counts them, never shown)
    case jgt::G_DELETE: if (g_rec_files < 0) g_rec_files = recordings(false); g_val = jgt::delete_value(g_rec_files, g_del.asked()); break;
    default: g_val = ""; break;
    }
    return g_val.c_str();
}
// dir: -1 Left, +1 Right, +2 Cross
extern "C" void jsp_ghost_menu_change(int row, int dir)
{
    const int id = id_of(row);
    g_go = 0;
    if (id == jgt::G_RECORD) { read_consent(); if (g_consent.press(dir)) save_record(g_consent.on()); g_gen++; return; }
    if (id == jgt::G_ONLINE) {   // GT1: only once Record my fights is consented; the recorder reads it at the next start
        read_consent(); if (!jgt::online_row(g_consent)) return;
        if (g_online.press(dir)) { save_key("JSP_GHOST_RECORD_ONLINE", g_online.on(), "Also record online matches");
                                   say("Also record online matches %s", g_online.on() ? "on (the player agreed in the Training menu; from the next start)" : "off"); }
        return;
    }
    if (id == jgt::G_DELETE) {   // GT1: Cross asks, a second Cross deletes every recording on this PC
        if (g_del.press(dir)) { const int n = recordings(true); char b[16]; std::snprintf(b, sizeof b, "%d", n); say("Delete my recordings: %s files deleted", b); g_rec_files = -1;
#if JSP_GT_CC
            clear_stats();   // owner 13.R.2: the per-match counts go too
#endif
        }
        return;
    }
    g_del.forget();
    std::string w; if (!usable(&w)) return;
    if (post_match() && (id == jgt::G_START || id == jgt::G_LEVEL || id == jgt::G_BACK || id == jgt::G_DRILL) && dir == 2) {
        say("refused after the Results: the game's list there is not its pause (its row 3 is not Restart)"); return; }
    ensure_list();
#if JSP_GT_CC
    g_cc_note.clear();
    if (id == jgt::G_STYLE) {   // the Workshop's Style row's rule (60 % floor, toasts): Left / Right a preset, Square Use suggested
        if (!picked() || !picked()->ok) return;
        if (dir == 2) { if (g_flow.live() && g_tune_pending) cc_ask_restart("style"); return; }   // a match: Cross asks the restart
        const int r = model_row(jgw::R_PRESET);
        if (r >= 0 && (dir == -1 || dir == 1 || dir == 3)) model().key(r, dir == -1 ? jgw::kLeft : dir == 1 ? jgw::kRight : jgw::kSquare);
        if (dir == 3 && g_flow.live() && g_tune_pending) cc_ask_restart("suggested");
        g_gen++;
        return;
    }
    if (id == jgt::G_MYGHOST) { if (dir == 2 && picked() && picked()->ok) { model().open(); g_gen++; } return; }
    if (id >= jgt::G_ADV1 && id <= jgt::G_ADV3) {   // Cross does it, Square the ghost part, Triangle its Why? card (lane 5's Model)
        const jgw::Key k = dir == 2 ? jgw::kCross : dir == 3 ? jgw::kSquare : dir == 4 ? jgw::kTriangle : jgw::kCircle;
        if (k == jgw::kCircle) return;
        model().refresh();
        model().advice_key(id - jgt::G_ADV1, k);
        if (k == jgw::kSquare && g_flow.live() && g_tune_pending) cc_ask_restart("advice");
        g_gen++;
        return;
    }
    if (dir >= 3) return;   // Square / Triangle / Select mean nothing on gt0's rows
#endif
    switch (id) {
    case jgt::G_GHOST:
        if (g_flow.live() || g_list.size() < 2 || dir == 2) return;
        if (picked()) g_lv_mem[picked()->e.path] = g_flow.next_level();   // GT1: each ghost keeps its own level this session
        g_pick = (g_pick + (dir < 0 ? (int)g_list.size() - 1 : 1)) % (int)g_list.size();
        if (picked()) { const auto it = g_lv_mem.find(picked()->e.path); g_flow.set_next(it != g_lv_mem.end() ? it->second : jgt::kDefaultLevel); }
        g_gen++;   // the "Fight <alias>" row label follows
        break;
    case jgt::G_LEVEL:
        if (dir == 2) {   // Cross: in a match with another level chosen, ask the game to restart at it
            int was = -1;
            if (g_flow.live() && g_flow.next_level() != g_flow.level() && set_time(jgt::kStandardTime, &was)) { g_time_was = was; g_go = g_flow.restart_at(); }
            return;
        }
        g_flow.set_next(jgt::level_step(g_flow.next_level(), dir));
        g_gen++;
        if (!g_flow.live() && g_flow.armed()) { jsp_ghost_gt_level(g_flow.next_level());
#if JSP_GT_CC
            cc_level(g_flow.next_level());
#endif
        }
        break;
    case jgt::G_START: {
        if (dir != 2 || !picked() || !picked()->ok) return;
        int was = -1;
        if (set_time(jgt::kStandardTime, &was)) { g_time_was = was; g_go = g_flow.start(); say("Start Ghost Match: the game's Restart is asked"); }
        break; }
    case jgt::G_DRILL: {   // GT1: "Practice this": the game's Restart, then practice rules with the ghost at the spot where you lost
        if (dir != 2 || g_flow.drill() || !jgt::drill_of(panel_report()).ok || !picked() || !picked()->ok) return;
        g_drill_report = panel_report();
        int was = -1;
        if (set_time(0, &was)) { g_time_was = was; g_go = g_flow.drill_req(); say("Practice this: the game's Restart is asked"); }
        break; }
    case jgt::G_BACK: {
        if (dir != 2) return;
        if (g_flow.drill()) {   // GT1: End drill: no restart (the rules are practice already); the ghost lets go, the settings come back
            if (g_flow.end_drill()) { g_place_kind = 0; jsp_ghost_gt_disarm("End drill");
#if JSP_GT_CC
                g_drill_cc = false;
#endif
                say("the drill ended: practice as before"); g_gen++;
                if (g_rules.active()) { state_set(g_rules.leave()); const int k = jsp_tr_redummy(); char b[16]; std::snprintf(b, sizeof b, "%d", k);
                                        say("practice settings put back (dummy pads back on their driver: %s)", b); } }   // g17: at once, not on a later tick
            return;
        }
        int was = -1;
        if (set_time(0, &was)) { g_time_was = was; g_go = g_flow.back(); say("Back to Training: the game's Restart is asked"); }
        break; }
    default: break;
    }
}
extern "C" int jsp_ghost_menu_go(void) { const int r = g_go; g_go = 0; return r; }
// the windows came up again: a request still pending means the game's Yes / No got a No (or Circle)
// FIX (run g3): after a Yes the game shows its pause list for a moment on row 0 before the restart; a No (or Circle) brings it back on the
// Restart row. Only the latter is a No.
extern "C" void jsp_ghost_menu_opened(int game_row)
{
    g_nudge.reset();   // g7: the menu takes the pad while its windows are on, so the pad hook may not see the request end
#if JSP_GT_CC
    g_menu_up = true;
    if (g_cc_req && game_row == jgt::kGameRestart) {   // our restart for the edits: No keeps them waiting for the next match
        g_cc_req = false; if (g_time_was >= 0) set_time(g_time_was, nullptr); g_time_was = -1;
        say("the game's Restart was declined: your edits play from the next match"); return;
    }
    if (g_flow.pending() == jgt::kReqDrill && game_row == jgt::kGameRestart) g_drill_cc = false;
#endif
    // SGM: a seen Yes whose box answered otherwise after all (the list back on the Restart row): taken back, as a No
    if (g_commit_at && g_commit_seen && game_row == jgt::kGameRestart && !g_flow.pending()) {
        if (g_time_was >= 0) set_time(g_time_was, nullptr);
        g_time_was = -1;
        commit_undo("the pause list came back on Restart after the Yes");
        return;
    }
    // SGM: the backup Yes: the game's list back on row 0 is its after-Yes list (run g3); a request still waiting commits here
    bool waiting = g_flow.pending() != 0;
#if JSP_GT_CC
    waiting = waiting || g_cc_req;
#endif
    if (game_row == 0 && waiting) {
        snap_at_yes();
        commit_now(GetTickCount64(), true, "the pause list back on row 0");
        g_snap_check = g_commit_at ? 1 : 0;
        return;
    }
    if (!g_flow.pending() || game_row != jgt::kGameRestart) return;
    say("the game's Restart was declined: nothing changes");
    if (g_time_was >= 0) set_time(g_time_was, nullptr);
    g_time_was = -1;
    g_flow.revert();
}
extern "C" void jsp_ghost_menu_closed(void)
{
    g_consent.forget_ask(); g_online.forget_ask(); g_del.forget(); g_rec_files = -1;
#if JSP_GT_CC
    g_cc_note.clear();
    g_menu_up = false;   // a rebuild still running is cancelled on the next tick (it runs only while paused): the old ghost stays
    if (model().active()) model().close();   // the pause closed with the Workshop open: a match asks its restart once (lane 5's close)
#endif
    if (g_explain_shown) { g_explain_shown = false; read_progress(); if (!jgt::explainer_seen(g_prog)) { jgt::mark_explainer_seen(&g_prog); save_progress(); } }
}

// GT1: the first-time flow's third press. While a ghost row's Restart request waits for the game's Yes / No box (pause depth 1), its cursor
// is moved from No to Yes once (jgt::box_nudge), so Cross starts the match. jsp_game.cpp game_pad_filter, port 0, after jsp_gt_tick.
extern "C" void jsp_gt_pad(uint32_t port, uint16_t* b)
{
    jgt::BoxNudge& nudge = g_nudge;
    if (port != 0) return;
#if JSP_GT_CC
    g_p1_buttons = *b;   // lane 1's support-call count reads Player 1's buttons (the default layout's L1)
    if (!g_flow.pending() && !g_cc_req) { nudge.reset(); g_yes_edge.reset(); return; }
#else
    if (!g_flow.pending()) { nudge.reset(); g_yes_edge.reset(); return; }
#endif
    int depth = -1, row = 0;
    const bool box = jsp_tr_pause_info(&depth, &row) && depth >= 1;
    const bool was_done = nudge.done;
    if (const uint16_t add = nudge.poll((unsigned)GetTickCount64(), box, row)) *b = (uint16_t)((*b & ~0x0050u) | add);   // Up alone, no Down
    if (nudge.done && !was_done) { std::printf("[ghostgt] the game's box: cursor %s\n", row != nudge.row0 ? "moved to Yes" : "left as it was (time)"); std::fflush(stdout); }
    // SGM: Cross on the box's Yes (in the word the game gets now): the request commits here, before the game runs its Restart, with the
    // fighters taken as they stand (the proof of the Restart is their reset)
    if (g_yes_edge.poll(box && depth == 1, row, *b)) {
        snap_at_yes();
        std::printf("[ghostgt] the game's box: Cross on Yes (row %d): committed now; fighters %s\n", row, snap_text(g_snap_yes).c_str()); std::fflush(stdout);
        commit_now(GetTickCount64(), true, "Cross on Yes, seen");
        g_snap_check = g_commit_at ? 1 : 0;
    }
}

// GT1: everything the ghost screens show, in one struct (jgt::Panel), for the menu painter (lane menu-a)
extern "C++" bool jsp_ghost_gt_panel2(jgt::Panel* p)
{
    if (!p) return false;
    *p = jgt::Panel();
    ensure_list(); read_progress();
    p->match = g_flow.live();
    p->level = g_flow.live() ? g_flow.level() : g_flow.next_level();
    const Item* it = picked();
    if (it) { p->alias = it->e.alias; p->matches = it->e.matches; p->house = it->e.house; p->tags = it->ok ? it->e.tags : std::vector<std::string>{ it->why }; }
    p->think = think_now(&p->stats);
    if (it && it->ok) {   // no have_vs / vs: no win / loss shown (owner 2026-11-30)
                        p->fight_label = jgt::fight_label(it->e.alias, p->level); }
    p->explainer_due = !jgt::explainer_seen(g_prog);
    // GT1: the after-match panel (the last finished ghost match) and the drill
    p->have_report = have_panel(); p->report = panel_report();
    p->lost = jgt::lost_value(panel_report()); p->lost_help = jgt::lost_help(panel_report());
    p->go_to = jgt::goto_value(panel_report()); p->go_to_help = jgt::goto_help(panel_report());
    p->drill = g_flow.drill(); p->drill_spot = jgt::drill_of(panel_report());
    p->result = g_last_result; p->end_state = g_last_end;
#if JSP_GT_CC
    {   // creative control (lane 5's Panel fields): the advice from the player's own matches, what still waits for data, Original play, the preset
        const jgt::Panel c = cc_panel();
        p->advice = c.advice; p->waiting = c.waiting; p->like = c.like; p->preset = c.preset;
        if (g_flow.drill() && g_drill_cc) p->drill_spot.text = jgd::words(g_drill_spec);
    }
#endif
    return p->match;
}

/* GT1: the ghost screens' data for the menu painter (lane menu-a styles them; this file keeps the meaning). Pure reads on the pad-read
 * thread. think: "What would they do?" now; st: this match's numbers; vs: your record against this ghost at this level (null when none). */
extern "C++" bool jsp_ghost_gt_panel(jgt::Think* think, jgh::Stats* st, const jgt::Progress::Row** vs, std::string* alias, int* level)
{
    jgh::Stats s; const jgt::Think t = think_now(&s);
    if (think) *think = t;
    if (st) *st = s;
    read_progress();
    const Item* it = picked();
    if (vs) *vs = it && it->ok ? g_prog.find(it->e.alias, it->e.character, g_flow.level()) : nullptr;
    if (alias) *alias = it ? it->e.alias : std::string();
    if (level) *level = g_flow.level();
    return g_flow.live();
}
#endif  // JSP_US_CODE
