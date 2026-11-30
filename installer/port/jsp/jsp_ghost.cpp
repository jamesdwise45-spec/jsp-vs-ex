/* ENHANCEMENT (opt-in, off by default): the ghost CPU, Phases 1-2. With JSP_GHOST_PLAY=<file.jghost>, a ghost built from recordings
 * (installer/tools/ghost_build.py) plays one CPU slot of an OFFLINE fight -- by default setup slot 2, the human's opponent --
 * for the whole match. Pure part (file, key, policy): jsp_ghost_core.h, host-tested by installer/tools/ghost_core_test.cpp.
 *
 * Settings (play_settings.txt or the environment): JSP_GHOST_PLAY=<file>, JSP_GHOST_LEVEL=1..4 (Easy, Normal, Hard, Full; default the
 * file's), JSP_GHOST_HOUSE=<file> (asked when the ghost has no answer), JSP_GHOST_SLOT=<0..3> (default 2), JSP_GHOST_TRACE=1.
 *
 * How it plays (Phase 2): the slot stays on the game's AI driver and the AI keeps thinking. Each frame the AI driver (func_000BDD48,
 * enter jsp_six_aipad_enter / leave jsp_six_noop in feat_3v3.cpp) makes the slot's input {action word, sticks}; on leave the ghost puts
 * in the word a human pad would have made from the ghost's buttons and stick (jgh::driver_out, jsp_ghost_core.h). The fighter then reads
 * the ghost as it reads a player. When the ghost (and the house ghost) has no trusted answer, the AI's own output is left alone for 30
 * ticks: the game's CPU plays, then the ghost asks again. Sticks are made from the fighter's own camera (its right / look rows).
 * Phase 1's port-1 route (the pad handed to the human driver) never reached the slot (P1_RESULTS.md section 4) and is gone.
 * Slot 0 (TEST layout) still plays Player 1's pad through port 0.
 *
 * Offline only: it acts only while the recorder's gate holds (no rollback / online session, the battle mode is not the online one), the
 * fight HUD is up and the slot is a CPU of the ghost's character; the instant the gate closes the pad goes back to the CPU driver. A
 * rollback session also refuses to start while JSP_GHOST_PLAY is set (jsp_session_registry.h kDebugSwitches). Rollback code is not touched.
 * Determinism: one splitmix64 per fight, seeded from the game's own fight seed (setup +0x1C), the ghost body's SHA-256 and the fight number.
 * Cost when off: g_ghost_play_on is 0 and nothing here runs. */
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif
#include "ppu_recomp.h"
#include "jsp_ghost_rec.h"
#include "jsp_ghost_core.h"

extern "C" int jsp_setting_get(const char* key, char* out, int n);   // jsp_settings.cpp
extern "C" int jsp_tr_two_players(void);                              // jsp_game.cpp: Free Battle > 2 Players (port 1 is a human)
extern "C" int jsp_ghost_training(void);                              // jsp_game.cpp: 0 no Training, 1 Training, 2 Turn-based Training
extern "C" uint32_t jsp_ghost_mode_vt(void);                          // jsp_ghost_rec.cpp: the battle mode object's class
extern "C" int jsp_tr_paused(void);                                   // jsp_game.cpp: the game's pause menu is up

extern "C" volatile int g_ghost_play_on = 0;

namespace {

constexpr uint32_t kSetup = 0x009540E4u, kSetupP = 0x0095158Cu;
constexpr uint32_t kStill = 300;   // ticks (10 s) of nobody moving, acting or losing health: the match is over (result) or frozen
constexpr uint32_t kPadVt = 0x00875858u, kCamVt = 0x00874DF8u, kCamUpdate = 0x0006FF10u;

bool plausible(uint32_t p) { return p >= 0x10000u && p < 0xF0000000u && !(p & 3u); }
float fget(uint32_t ea) { union { uint32_t u; float f; } c; c.u = vm_read32(ea); return c.f; }
uint32_t setup_field(int slot, uint32_t off) { return kSetup + 0x2Cu * (uint32_t)slot + off; }
bool pad_getter(uint32_t t)
{
    return t == 0x0009D5ACu || t == 0x0009D680u || t == 0x0009D6A8u || t == 0x0009D6D0u || t == 0x0009D6D8u || t == 0x0009D728u || t == 0x0009D750u;
}

jgh::Ghost g_ghost, g_house;
bool g_have_house = false;
// GT0 (feat_ghost_training.cpp, the Training menu's Ghost Match): a ghost chosen in the menu waits here until the next fight opens (the
// fight in play keeps its ghost); g_gt_armed lets the ghost play Training's fights (the mode allow-list) while ghost mode is on.
jgh::Ghost g_gt_next;
bool g_gt_next_ready = false, g_gt_armed = false, g_env_play = false;
jgh::Stats g_gt_last;   // the numbers of the last ghost fight (the summary rows show them after it ended)
// Creative control (jsp_ghost_tune.h, lane 2): the player's edits and the drill filter the Policy reads at each decision. Two buffers
// each, so a change never rewrites the copy the Policy points at (a change applies at the next decision). The menu (feat_ghost_training.cpp)
// calls in on the pad-read thread, as for the other GT0 calls.
jgh::Tune g_tune[2]; int g_tune_i = -1;        // -1: no tune (the plain ghost)
jgh::Tune g_gt_next_tune; bool g_gt_next_tune_on = false;   // the armed ghost's tune, taken with it at the next fight
jgh::Filter g_filter[2]; int g_filter_i = -1;   // -1: no filter
const jgh::Tune* tune_ptr() { return g_tune_i >= 0 ? &g_tune[g_tune_i] : nullptr; }
const jgh::Filter* filter_ptr() { return g_filter_i >= 0 ? &g_filter[g_filter_i] : nullptr; }
int g_level = 4, g_slot = 2;
uint32_t g_home = 3;   // the slot's own driver (3 CPU; 1 for Player 1 in the slot-0 test mode), put back when the ghost lets go
unsigned g_modes = jgh::kAllowFreeBattle;   // JSP_GHOST_MODES
bool g_trace_on = false;
bool g_ngram_on = true;   // JSP_GHOST_NGRAM ("0" = off): the sequence layer when the ghost file has an ngrm section
int g_norepeat = 0;     // JSP_GHOST_NOREPEAT (off = 0): jgh::Policy::set_no_repeat
bool g_stars_on = false;   // JSP_GHOST_CPU_STARS=1: the CPU fallback's COM level follows the ghost level (jgh::fallback_com_level)
int g_stars_saved = -1;    // the slot's own COM level (setup +0x18) while the ghost's is written, -1 = nothing written

std::mutex g_mu;   // the notes (game threads) against the tick (pad read)
std::vector<uint32_t> g_pads;   // pad objects seen this fight
std::vector<uint32_t> g_cams;   // camera objects seen this fight

struct Live {
    bool on = false;            // the ghost plays this fight
    bool refused = false;       // this fight was checked and the ghost does not play it
    uint32_t pad = 0;           // the slot's pad object
    bool flipped = false;       // slot-0 test mode: the pad is on the human driver (the ghost's)
    uint16_t b = 0; uint8_t lx = 128, ly = 128;   // the ghost's pad this tick
    bool serve = false;         // a CPU slot: the ghost's word replaces the AI driver's output this tick
    jgh::DriverOut out;         // that word and sticks
    uint32_t unit = 1;          // the slot's battle unit (the AI driver's r4)
    uint32_t ai_calls = 0, ai_served = 0, ai_other = 0;   // AI driver calls for the unit, of them replaced; calls for other units
    uint32_t p1pad = 0, chk_n = 0, chk_cur = 0, chk_prev = 0, chk_said = 0, exp_prev = 0; double stick_err = 0; uint32_t stick_n = 0;
    jgh::Policy pol;
    jgh::Obs me_o, op_o; int32_t vg_o = -1; bool have_o = false;   // the last tick's situation (the pause panel reads it)
    uint32_t fight = 0, ticks = 0, cam_miss = 0, served = 0, still = 0;
    bool moved = false;
    jgr::Row last;
    double us_sum = 0, us_max = 0;
    FILE* trace = nullptr;
} g;

bool read_file(const char* path, std::vector<uint8_t>* out)
{
    out->clear();
    FILE* f = std::fopen(path, "rb");
    if (!f) return false;
    uint8_t buf[65536]; size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) { out->insert(out->end(), buf, buf + n); if (out->size() > jgh::kMaxFile) break; }
    std::fclose(f);
    return true;
}

bool load_one(const char* key, jgh::Ghost* g)
{
    char p[512] = {};
    if (!jsp_setting_get(key, p, sizeof p) || !p[0]) return false;
    std::vector<uint8_t> d;
    std::string why;
    const char* pn = p; for (const char* q = p; *q; q++) if (*q == '\\' || *q == '/') pn = q + 1;   // logs name the file only (support bundles)
    if (!read_file(p, &d)) { std::printf("[ghost] refused %s: cannot read the file\n", pn); std::fflush(stdout); return false; }
    if (!jgh::load(d.data(), d.size(), g, &why)) { std::printf("[ghost] refused %s: %s\n", pn, why.c_str()); std::fflush(stdout); return false; }
    std::printf("[ghost] loaded %s (%s): char %u, alias %s, %s, gameplay %08X, recorder build %08X, keys L0..L3 %zu/%zu/%zu/%zu, actions %zu, matches %u%s\n",
                pn, key, g->character, g->alias.c_str(), (g->flags & 1) ? "house ghost" : "player ghost", g->gameplay, g->build, g->keys[0].size(),
                g->keys[1].size(), g->keys[2].size(), g->keys[3].size(), g->act.size(), g->matches, g->style.on ? ", style profile" : "");
    std::fflush(stdout);
    return true;
}

void set_driver(uint32_t pad, uint32_t d)
{
    if (!plausible(pad) || vm_read32(pad) != kPadVt) return;
    if (vm_read32(pad + 0x18) != d) { vm_write32(pad + 0x18, d); vm_write32(pad + 0x1FC, d); }
}

void release(const char* why)
{
    if (g_slot == 0 && (g.flipped || (g.pad && g_home == 1))) { set_driver(g.pad, g_home); g.flipped = false; }
    g.b = 0; g.lx = g.ly = 128; g.serve = false;
    if (g.on) {
        const jgh::Stats& s = g.pol.stats();
        g_gt_last = s;
        const double n = s.decisions ? s.decisions : 1;
        std::printf("[ghost] fight %u over (%s): %u ticks, decisions %u, L0 %.0f%% L1 %.0f%% L2 %.0f%% L3 %.0f%% house %.0f%% cpu %.0f%% mistakes %.0f%%, "
                    "interrupts %u, punished %u, cpu ticks %u, classes n%u m%u l%u h%u s%u a%u g%u, no camera %u ticks, served %u, AI driver calls %u (replaced %u, "
                    "other units %u), us avg %.1f max %.1f\n",
                    g.fight, why, s.ticks, s.decisions, 100 * s.src[0] / n, 100 * s.src[1] / n, 100 * s.src[2] / n, 100 * s.src[3] / n, 100 * s.src[4] / n,
                    100 * s.src[5] / n, 100 * s.src[6] / n, s.interrupts, s.punished, s.cpu_ticks, s.cls[0], s.cls[1], s.cls[2], s.cls[3], s.cls[4], s.cls[5],
                    s.cls[6], g.cam_miss, g.served, g.ai_calls, g.ai_served, g.ai_other, g.ticks ? g.us_sum / g.ticks : 0.0, g.us_max);
        if (!g_ghost.ngram.empty()) std::printf("[ghost] fight %u: sequence layer %s: %u of %u decisions right after a hit used it\n", g.fight, g_ngram_on ? "on" : "off (JSP_GHOST_NGRAM=0)", s.ngram, s.decisions);
        if (g_norepeat) std::printf("[ghost] fight %u: anti-repetition (%d in a row) left out a repeated pick %u times\n", g.fight, g_norepeat, s.no_repeat);
        if (s.tuned) std::printf("[ghost] fight %u: creative control: %u of %u decisions with the edits (%s), %u ladder steps skipped (all banned), %u drill holds\n",
                                 g.fight, s.tuned, s.decisions, tune_ptr() ? jgh::tune_summary(*tune_ptr()).c_str() : "drill filter only", s.ban_skips, s.src[jgh::kSrcHold]);
        if (g.chk_n) std::printf("[ghost] fight %u: key map check on Player 1's input block (%u ticks): the block's word matched the mapped pad "
                                 "%.1f%% (same tick) / %.1f%% (tick before); stick mean error %.3f over %u ticks\n", g.fight, g.chk_n,
                                 100.0 * g.chk_cur / g.chk_n, 100.0 * g.chk_prev / g.chk_n, g.stick_n ? g.stick_err / g.stick_n : 0.0, g.stick_n);
        std::fflush(stdout);
    }
    if (g.trace) { std::fclose(g.trace); g.trace = nullptr; }
    if (g_stars_saved >= 0) {   // the player's own stars for the slot again (the character select shows them next time)
        vm_write32(setup_field(g_slot, 0x18), (uint32_t)g_stars_saved);
        g_stars_saved = -1;
    }
    g.on = false;
}

jgh::Obs obs_of(const jgr::Fighter& f) { jgh::Obs o; o.ok = f.ok; o.x = f.x; o.y = f.y; o.z = f.z; o.yaw = f.yaw; o.hp = f.hp; o.hp_max = f.hp_max; o.act = f.act; return o; }

// the camera whose fighter place (+0xA0 x, +0xA8 z) is this fighter's: its right (+0x50/+0x58) and look (+0x70/+0x78) rows
bool camera_rows(float x, float z, double* rx, double* rz, double* lx, double* lz)
{
    std::vector<uint32_t> cams;
    { std::lock_guard<std::mutex> lk(g_mu); cams = g_cams; }
    uint32_t best = 0; double bd = 0.75 * 0.75;
    for (uint32_t c : cams) {
        if (vm_read32(c) != kCamVt) continue;
        const double dx = fget(c + 0xA0) - x, dz = fget(c + 0xA8) - z, d = dx * dx + dz * dz;
        if (d < bd) { bd = d; best = c; }
    }
    if (!best) return false;
    *rx = fget(best + 0x50); *rz = fget(best + 0x58); *lx = fget(best + 0x70); *lz = fget(best + 0x78);
    return std::isfinite(*rx) && std::isfinite(*rz) && std::isfinite(*lx) && std::isfinite(*lz) && (std::fabs(*lx) + std::fabs(*lz)) > 1e-3;
}

std::string run_dir()
{
#ifdef _WIN32
    char p[MAX_PATH * 2];
    const DWORD n = GetModuleFileNameA(NULL, p, sizeof p);
    if (!n || n >= sizeof p) return "run";
    std::string s(p, n);
    const size_t sl = s.find_last_of("\\/");
    return (sl == std::string::npos ? std::string(".") : s.substr(0, sl)) + "\\run";
#else
    return "run";
#endif
}

int unit_of_slot(int s);
uint32_t find_pad_of(uint32_t unit);

// a new fight: is this fight the ghost's? (the slot takes part, is a CPU and plays the ghost's character; 1 Player: port 1 is free)
void start(uint32_t fight_no)
{
    if (g_gt_next_ready) {   // GT0: the menu's choice (and its tune)
        g_ghost = std::move(g_gt_next); g_gt_next = jgh::Ghost(); g_gt_next_ready = false;
        if (g_gt_next_tune_on) { const int i = g_tune_i == 0 ? 1 : 0; g_tune[i] = g_gt_next_tune; g_tune_i = i; } else g_tune_i = -1;
        g_gt_next_tune_on = false;
    }
    g.have_o = false;
    g.refused = true; g.on = false; g.fight = fight_no; g.ticks = 0; g.cam_miss = 0; g.served = 0; g.us_sum = g.us_max = 0; g.pad = 0; g.flipped = false;
    g.serve = false; g.ai_calls = g.ai_served = g.ai_other = 0; g.p1pad = 0; g.chk_n = g.chk_cur = g.chk_prev = g.chk_said = 0; g.exp_prev = 0;
    g.stick_err = 0; g.stick_n = 0; g.unit = (uint32_t)unit_of_slot(g_slot);
    { const int kind = jgh::mode_kind(jsp_ghost_mode_vt(), jsp_ghost_training());
      const unsigned modes = g_gt_armed ? (g_modes | jgh::kAllowTraining) : g_modes;   // GT0: Ghost Match in Training
      if (!jgh::mode_allowed(kind, modes)) { std::printf("[ghost] fight %u: %s (mode class %08X) is not in the ghost's modes (%s): off\n", fight_no, jgh::mode_name(kind),
                                                         jsp_ghost_mode_vt(), (g_modes & jgh::kAllowTraining) ? ((g_modes & jgh::kAllowFreeBattle) ? "Free Battle, Training" : "Training") : "Free Battle"); std::fflush(stdout); return; } }
    if (vm_read32(setup_field(g_slot, 0x08)) == 2) { std::printf("[ghost] fight %u: slot %d does not take part: off\n", fight_no, g_slot); std::fflush(stdout); return; }
    // slot 0 (TEST, JSP_GHOST_SLOT=0): the ghost plays Player 1's pad through port 0, against the game's CPU (unattended checks; port 0 always
    // exists, port 1 only with a second device: cellPad.c). Any other slot must be a CPU: the ghost goes into its AI driver's output.
    if (g_slot == 0 ? vm_read32(setup_field(0, 0x00)) != 0 : vm_read32(setup_field(g_slot, 0x00)) != 2) {
        std::printf("[ghost] fight %u: slot %d is not %s: off\n", fight_no, g_slot, g_slot == 0 ? "on the pad" : "a CPU"); std::fflush(stdout); return; }
    g_home = g_slot == 0 ? 1u : 3u;
    if (jsp_tr_two_players()) { std::printf("[ghost] fight %u: 2 Players (port 1 is a human): off\n", fight_no); std::fflush(stdout); return; }
    const uint32_t ch = vm_read32(setup_field(g_slot, 0x0C));
    if (ch != g_ghost.character) { std::printf("[ghost] fight %u: slot %d plays character %u, the ghost is %u's: off\n", fight_no, g_slot, ch, g_ghost.character); std::fflush(stdout); return; }
    const uint32_t sp = vm_read32(kSetupP);
    const uint32_t seed = plausible(sp) ? vm_read32(sp + 0x1C) : 0;
    g.pol.reset(&g_ghost, (g_have_house && g_house.character == g_ghost.character) ? &g_house : nullptr, g_level, jgh::fight_seed(seed, g_ghost.sha, fight_no));
    g.pol.set_no_repeat(g_norepeat);
    g.pol.set_ngram(g_ngram_on);
    g.pol.set_tune(tune_ptr()); g.pol.set_filter(filter_ptr());   // nullptr = the plain ghost, bit for bit
    g.refused = false; g.on = true;
    if (g_stars_on && g_slot != 0) {   // the CPU fallback (a miss: 30 ticks of the game's AI) at the ghost level's stars. ASSUMPTION: the AI reads the
        // setup slot's COM level (+0x18, 0..4 = 1..5 stars, feat_3v3.cpp) while the fight runs; a run must show it (offline only: a ghost never plays online)
        const uint32_t cur = vm_read32(setup_field(g_slot, 0x18));
        const int want = jgh::fallback_com_level(g_level);
        if (cur <= 4 && (int)cur != want) {
            g_stars_saved = (int)cur;
            vm_write32(setup_field(g_slot, 0x18), (uint32_t)want);
            std::printf("[ghost] fight %u: CPU fallback at %d stars (level %d; the slot had %u)\n", fight_no, want + 1, g_level, cur + 1); std::fflush(stdout);
        }
    }
    if (g_trace_on) {
        char nm[64]; const std::time_t now = std::time(nullptr); std::tm lt{};
#ifdef _WIN32
        localtime_s(&lt, &now);
#else
        localtime_r(&now, &lt);
#endif
        std::strftime(nm, sizeof nm, "ghost_trace_%Y%m%d-%H%M%S.csv", &lt);
        const std::string p = run_dir() + "\\" + nm;
        g.trace = std::fopen(p.c_str(), "wb");
        if (g.trace) std::fprintf(g.trace, "# ghost trace, fight %u, level %d, slot %d, seed %08X\ntick,src,level,delay,cls,key,action,weight,why,buttons,lx,ly,my_act,opp_act\n", fight_no, g_level, g_slot, seed);
    }
    std::printf("[ghost] fight %u: the ghost (%s, level %d%s) plays slot %d (unit %u%s), character %u, fight seed %08X\n", fight_no, g_ghost.alias.c_str(),
                g_level, g_have_house ? ", house ghost behind it" : "", g_slot, g.unit, g_slot ? ", through its AI driver" : ", Player 1's pad", ch, seed);
    std::fflush(stdout);
}

// the slot's pad object. Run p1_g1smoke (2 vs 2): the pad's +0x14 is the fighter's BATTLE UNIT (unit 0 slot 0, 1 slot 2, 2 slot 1, 3 slot 3,
// as STATE_MAP.md), and +0x08 is its owner object; so the pad is the one whose +0x14 is the slot's unit and whose +0x08 is an owner object
// (class 0x00876538). In a 1 vs 1 the units are 0 and 1 (slot 2 = unit 1 again).
constexpr uint32_t kOwnerVt = 0x00876538u;
int unit_of_slot(int s) { return s == 0 ? 0 : s == 1 ? 2 : s == 2 ? 1 : 3; }
uint32_t find_pad() { return find_pad_of((uint32_t)unit_of_slot(g_slot)); }
uint32_t find_pad_of(uint32_t unit)
{
    std::lock_guard<std::mutex> lk(g_mu);
    for (uint32_t p : g_pads) {
        if (vm_read32(p) != kPadVt || vm_read32(p + 0x14) != unit) continue;
        const uint32_t o = vm_read32(p + 0x08);
        if (plausible(o) && vm_read32(o) == kOwnerVt) return p;
    }
    return 0;
}

// Key map check (CPU-slot layout, every tick): Player 1's own input block (the pad driver's word, +0x204, under its mask +0x214, and its
// left stick floats +0x4D0/+0x4D4) against jgh::driver_out of Player 1's pad. It proves the map the ghost uses on its CPU slot with the
// game's own pad driver. The block is filled after the pad read, so this tick's block is compared with the tick before's pad too.
void check_keymap(const jgr::Row& r)
{
    if (!g.p1pad) g.p1pad = find_pad_of(0);
    const uint32_t p = g.p1pad;
    const jgh::DriverOut e = jgh::driver_out(r.pad.buttons, r.pad.lx, r.pad.ly);
    if (p && vm_read32(p) == kPadVt && vm_read32(p + 0x1FC) == 1) {
        const uint32_t mask = vm_read32(p + 0x214), w = vm_read32(p + 0x204);
        g.chk_n++;
        const bool cur = (e.word & mask) == w, prev = (g.exp_prev & mask) == w;
        if (cur) g.chk_cur++;
        if (prev) g.chk_prev++;
        if (!cur && !prev && g.chk_said < 12) {
            g.chk_said++;
            std::printf("[ghost] key map check: tick %u pad %04X %u %u: block word %08X (mask %08X), mapped %08X now / %08X before\n", r.tick,
                        r.pad.buttons, r.pad.lx, r.pad.ly, w, mask, e.word & mask, g.exp_prev & mask);
            std::fflush(stdout);
        }
        const double sx = fget(p + 0x4D0), sy = fget(p + 0x4D4), ex = e.lx * (2.0 / 254.0) - 1.0, ey = e.ly * (2.0 / 254.0) - 1.0;
        if (std::isfinite(sx) && std::isfinite(sy)) { g.stick_err += std::fabs(sx - ex) + std::fabs(sy - ey); g.stick_n++; }
    }
    g.exp_prev = e.word;
}

}  // namespace

// From jsp_ghost_rec_install (jsp_ghost_rec.cpp): 1 = a ghost loaded (the recorder's notes then run for it too).
extern "C" int jsp_ghost_play_install(void)
{
    char v[16] = {};
    if (!jsp_setting_get(jgh::kPlayKey, v, sizeof v) || !v[0]) return 0;
    if (!load_one(jgh::kPlayKey, &g_ghost)) return 0;
    g_have_house = load_one(jgh::kHouseKey, &g_house);
    g_level = g_ghost.level;
    if (jsp_setting_get(jgh::kLevelKey, v, sizeof v) && v[0] >= '1' && v[0] <= '4') g_level = v[0] - '0';
    if (jsp_setting_get(jgh::kSlotKey, v, sizeof v) && v[0] >= '0' && v[0] <= '3') g_slot = v[0] - '0';
    g_trace_on = jsp_setting_get(jgh::kTraceKey, v, sizeof v) && v[0] == '1';
    g_ngram_on = !(jsp_setting_get(jgh::kNgramKey, v, sizeof v) && v[0] == '0');
    g_norepeat = jgh::parse_norepeat(jsp_setting_get(jgh::kNoRepeatKey, v, sizeof v) ? v : nullptr);
    g_stars_on = jsp_setting_get(jgh::kStarsKey, v, sizeof v) && v[0] == '1';
    { char mv[64] = {}; g_modes = jgh::parse_modes(jsp_setting_get(jgh::kModesKey, mv, sizeof mv) ? mv : nullptr); }
    g_ghost_play_on = 1; g_env_play = true;
    std::printf("[ghost] ghost on: level %d (%s), slot %d, offline only, in %s; a rollback session refuses to start while %s is set\n", g_level,
                g_level == 1 ? "Easy" : g_level == 2 ? "Normal" : g_level == 3 ? "Hard" : "Full", g_slot,
                (g_modes & jgh::kAllowTraining) ? ((g_modes & jgh::kAllowFreeBattle) ? "Free Battle and Training" : "Training") : "Free Battle", jgh::kPlayKey);
    std::fflush(stdout);
    return 1;
}

// From jsp_ghost_rec_icall (only while the ghost is on): pad objects and cameras of this fight.
extern "C" void jsp_ghost_play_icall(uint32_t target, const uint64_t* gpr)
{
    const uint32_t o = (uint32_t)gpr[3];
    if (target == kCamUpdate) {
        if (!plausible(o) || vm_read32(o) != kCamVt) return;
        std::lock_guard<std::mutex> lk(g_mu);
        for (uint32_t c : g_cams) if (c == o) return;
        if (g_cams.size() < 16) g_cams.push_back(o);
    } else if (pad_getter(target)) {
        if (!plausible(o) || vm_read32(o) != kPadVt) return;
        std::lock_guard<std::mutex> lk(g_mu);
        for (uint32_t p : g_pads) if (p == o) return;
        if (g_pads.size() < 8) g_pads.push_back(o);
    }
}

// From jsp_ghost_rec_pad, once per game frame (port 0's read). live: the recorder's gate holds, the fight is on and its span open; opened:
// this is the fight's first tick; closed: the fight is over (its span closed) or the offline gate closed. Not live and not closed = the
// fight HUD is away for a moment (a KO cut, a hand-over): the pad goes neutral and the ghost waits. r: this tick's state.
extern "C++" void jsp_ghost_play_row(const jgr::Row& r, bool live, bool opened, bool closed, uint32_t fight_no)
{
    if (opened) {
        if (g.on || g.flipped) release("a new fight");
        { std::lock_guard<std::mutex> lk(g_mu); g_pads.clear(); g_cams.clear(); }
        start(fight_no);
        g.still = 0; g.moved = false;
    }
    if (closed) { if (g.on || g.flipped) release("the fight ended or the offline gate closed"); g.refused = false; return; }
    if (!g.on) return;
    if (!live || jsp_tr_two_players()) { g.b = 0; g.lx = g.ly = 128; g.serve = false; return; }   // a cut: the AI's own output, the ghost waits
    // the match is over (result) or frozen: nobody moved, acted or lost health for 45 ticks -> the game's CPU driver, a neutral pad
    { bool chg = false;
      for (int k = 0; k < jgr::kFighters; k++) {
          const jgr::Fighter& a = r.f[k]; const jgr::Fighter& b = g.last.f[k];
          if (a.ok != b.ok || a.x != b.x || a.z != b.z || a.act != b.act || a.hp != b.hp) chg = true;
      }
      g.last = r;
      if (chg) { if (g.still >= kStill) { std::printf("[ghost] fight %u: moving again after %u still ticks: the ghost plays on\n", g.fight, g.still); std::fflush(stdout); } g.still = 0; g.moved = true; }
      else g.still++;
      if (g.moved && g.still >= kStill) {   // only after the fight has moved once (the intros stand still too)
          if (g_slot == 0 && (g.flipped || g_home == 1)) { set_driver(g.pad, 3); g.flipped = false; }
          g.serve = false;
          if (g.still == kStill) { std::printf("[ghost] fight %u: the match looks over (everything stood still %u ticks): the CPU driver until it moves again\n", g.fight, kStill); std::fflush(stdout); }
          g.b = 0; g.lx = g.ly = 128; return;
      } }
#ifdef _WIN32
    LARGE_INTEGER q0, q1, qf; QueryPerformanceCounter(&q0);
#endif
    if (!g.pad) {
        g.pad = find_pad();
        if (g.pad) {
            std::printf("[ghost] fight %u: slot %d's pad object %08X (driver %u), %zu pads, %zu cameras\n", g.fight, g_slot, g.pad, vm_read32(g.pad + 0x18), g_pads.size(), g_cams.size());
            std::vector<uint32_t> pads; { std::lock_guard<std::mutex> lk(g_mu); pads = g_pads; }
            for (uint32_t p : pads) {   // the field map's evidence: which pad reads which port
                std::printf("[ghost]   pad %08X:", p);
                for (uint32_t off = 0; off < 0x40; off += 4) std::printf(" %08X", vm_read32(p + off));
                std::printf(" | +1F8 %08X %08X\n", vm_read32(p + 0x1F8), vm_read32(p + 0x1FC));
            }
            std::fflush(stdout);
        }
    }
    const jgr::Fighter& mf = r.f[g_slot];
    int opp = -1; double bd = 1e30;
    const int team = g_slot < 2 ? 0 : 1;
    for (int k = 0; k < jgr::kFighters; k++) {
        if ((k < 2 ? 0 : 1) == team || !r.f[k].ok || r.f[k].hp <= 0 || !mf.ok) continue;
        const double dx = r.f[k].x - mf.x, dz = r.f[k].z - mf.z, d = dx * dx + dz * dz;
        if (d < bd) { bd = d; opp = k; }
    }
    jgh::Obs me = obs_of(mf), op; if (opp >= 0) op = obs_of(r.f[opp]);
    g.me_o = me; g.op_o = op; g.vg_o = r.vg[team]; g.have_o = me.ok && op.ok;
    jgh::Trace tr{}; bool decided = false;
    const jgh::Out o = g.pol.tick(me, op, r.vg[team], g.trace ? &tr : nullptr, &decided);
    g.ticks++;
    uint16_t b = 0; uint8_t lx = 128, ly = 128;
    if (g_slot != 0) check_keymap(r);
    const bool ghost_plays = !o.cpu && (g_slot != 0 || g.pad);   // a CPU slot needs no pad object: its AI driver is found by unit
    if (!ghost_plays) {
        if (g_slot == 0 && g.pad && (g.flipped || g_home == 1)) set_driver(g.pad, 3);   // the game's CPU plays the slot meanwhile
        g.flipped = false; g.serve = false;
    } else {
        if (g_slot == 0 && !g.flipped) { set_driver(g.pad, 1); g.flipped = true; }
        b = o.buttons & jgh::kFightButtons;
        if (o.dir && opp >= 0) {
            const double dx = op.x - me.x, dz = op.z - me.z, l = std::sqrt(dx * dx + dz * dz);
            if (l > 1e-4) {
                double wx, wz, crx, crz, clx, clz;
                jgh::dir_world(o.dir, dx / l, dz / l, &wx, &wz);
                if (!camera_rows(me.x, me.z, &crx, &crz, &clx, &clz)) { g.cam_miss++; clx = dx / l; clz = dz / l; crx = clz; crz = -clx; }
                jgh::stick_for(wx, wz, crx, crz, clx, clz, o.mag, &lx, &ly);
            }
        }
    }
    g.b = b; g.lx = lx; g.ly = ly;
    if (ghost_plays && g_slot != 0) { g.out = jgh::driver_out(b, lx, ly); g.serve = true; }
    if (decided && g.trace)
        std::fprintf(g.trace, "%u,%u,%u,%u,%u,%016llX,%d,%.3f,%s,%u,%u,%u,%d,%d\n", r.tick, tr.src, tr.level, tr.delay, tr.cls, (unsigned long long)tr.key, tr.action,
                     tr.weight, tr.why, b, lx, ly, (int)me.act, opp >= 0 ? (int)op.act : -1);
    if (decided && g.trace && (g.pol.stats().decisions % 8) == 0) std::fflush(g.trace);   // a killed copy keeps its trace
    if (g.ticks % 900 == 0) {   // every 30 s: is the ghost playing?
        const jgh::Stats& s = g.pol.stats();
        std::printf("[ghost] fight %u: %u ticks, decisions %u, cpu ticks %u, served %u, AI driver calls %u replaced %u, pad %08X driver %u, my action %d\n",
                    g.fight, g.ticks, s.decisions, s.cpu_ticks, g.served, g.ai_calls, g.ai_served, g.pad, g.pad ? vm_read32(g.pad + 0x1FC) : 0u, (int)me.act);
        std::fflush(stdout);
    }
#ifdef _WIN32
    QueryPerformanceCounter(&q1); QueryPerformanceFrequency(&qf);
    const double us = (q1.QuadPart - q0.QuadPart) * 1e6 / (double)qf.QuadPart;
    g.us_sum += us; if (us > g.us_max) g.us_max = us;
#endif
}

// func_000BDD48(out, unit, ...), the AI driver: enter (from jsp_six_aipad_enter) notes the output and the stack pointer when the call
// is for the ghost's unit; leave (from jsp_six_noop, the leave of many hooks: the stack pointer picks this call's own leave) writes the
// ghost's word and sticks over the AI's. Nothing is written while the ghost has no answer (the AI's output stands), in a cut, after the
// match, or with the ghost off (feat_3v3.cpp calls these only while g_ghost_play_on).
namespace { thread_local uint32_t t_ai_out = 0; thread_local uint64_t t_ai_sp = 0; }
extern "C" void jsp_ghost_aipad_enter(ppu_context* ctx)
{
    if (!g.on || g_slot == 0) return;
    const uint32_t unit = (uint32_t)ctx->gpr[4];
    if (unit != g.unit) { g.ai_other++; return; }
    g.ai_calls++;
    if (!g.serve) return;
    t_ai_out = (uint32_t)ctx->gpr[3]; t_ai_sp = ctx->gpr[1];
}
extern "C" void jsp_ghost_aipad_leave(ppu_context* ctx)
{
    if (!t_ai_out || ctx->gpr[1] != t_ai_sp) return;
    const uint32_t o = t_ai_out; t_ai_out = 0; t_ai_sp = 0;
    if (!g.on || !g.serve || !plausible(o)) return;
    vm_write32(o, g.out.word);
    vm_write8(o + 4, g.out.lx); vm_write8(o + 5, g.out.ly); vm_write8(o + 6, g.out.rx); vm_write8(o + 7, g.out.ry);
    g.ai_served++; g.served++;
    static int said = 0;
    if (said < 3) { said++; std::printf("[ghost] the ghost's input went into unit %u's AI driver output (word %08X, stick %u %u)\n", g.unit, g.out.word, g.out.lx, g.out.ly); std::fflush(stdout); }
}

// jsp_ghost_rec.cpp, port 0's read after jsp_ghost_play_row (slot-0 test mode only): 1 = the ghost's pad replaced Player 1's.
extern "C" int jsp_ghost_play_pad0(uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (!g.on || !g.flipped || g_slot != 0) return 0;
    if (g_gt_armed && jsp_tr_paused()) return 0;   // GT0 test layout: the Training menu (and the game's pause list) keep the real pad
    *b = (uint16_t)(g.b | (g_gt_armed ? (*b & 0x0009u) : 0u)); *lx = g.lx; *ly = g.ly;   // GT0: Start / Select stay the player's (the pause)
    g.served++;
    return 1;
}

// ---- GT0: Ghost Training (feat_ghost_training.cpp). All on the pad-read thread, like jsp_ghost_play_row. ----
extern "C" int jsp_ghost_rec_runtime(int play_on, int record_on);   // jsp_ghost_rec.cpp: 0 = not this disc (US 1.00 only)
extern "C" int jsp_ghost_rec_span_open(void);

// THE DRIVER SEAM (GT0): the slot a Training ghost plays: slot 2, the human's opponent, through its AI driver's output (feat/ghost-p2).
// JSP_GHOST_SLOT=0 (test only) keeps Phase 1's layout: the ghost on Player 1's pad against the game's CPU.
extern "C" int jsp_ghost_gt_slot(void)
{
    char v[8] = {};
    if (jsp_setting_get(jgh::kSlotKey, v, sizeof v) && v[0] == '0') return 0;
    return 2;
}

// Load a ghost chosen in the Training menu and arm it for the next fight (the fight in play keeps its ghost). false + why on any failure.
// tune: the player's edits for it (copied and clamped against this ghost; nullptr = none, or the file's own "tune" section when it has one).
extern "C++" bool jsp_ghost_gt_arm(const char* path, const char* house, int level, std::string* why, const jgh::Tune* tune)
{
    if (house && *house) {   // Design B: the house ghost of that fighter answers when the player ghost has none
        std::vector<uint8_t> hd; jgh::Ghost h; std::string hw;
        if (read_file(house, &hd) && jgh::load(hd.data(), hd.size(), &h, &hw)) { if (!g.on) { g_house = std::move(h); g_have_house = true; } }
        else { std::printf("[ghost] GT0: house ghost %s refused: %s\n", house, hw.c_str()); std::fflush(stdout); }
    } else if (!g.on && !g_env_play) g_have_house = false;
    std::vector<uint8_t> d;
    if (!path || !read_file(path, &d)) { if (why) *why = "cannot read the file"; return false; }
    jgh::Ghost x;
    if (!jgh::load(d.data(), d.size(), &x, why)) return false;
    if (!jsp_ghost_rec_runtime(1, -1)) { if (why) *why = "not this disc"; return false; }
    g_level = level >= 1 && level <= 4 ? level : x.level;
    std::printf("[ghost] GT0: ghost %s (%s, character %u, %u matches) armed at level %d for the next fight\n", path, x.alias.c_str(), x.character, x.matches, g_level);
    jgh::Tune t; bool t_on = false;
    if (tune && tune->on) { t = *tune; t_on = true; }
    else if (!tune && jgh::tune_from_section(x, &t)) t_on = true;   // a shared ghost "with my edits" plays with them
    if (t_on) {
        const int lifted = jgh::tune_clamp(&t, x);
        const jgh::Likeness lk = jgh::likeness(x, nullptr, t, g_level);
        std::printf("[ghost] GT0: edits %s%s: original play %.0f%%, the CPU would fill in %.0f%%%s\n", jgh::tune_summary(t).c_str(), tune ? "" : " (the file's own)",
                    100 * lk.still_you, 100 * lk.cpu_fill, lifted ? " (the ban cap lifted some bans)" : "");
    }
    std::fflush(stdout);
    if (g.on) { g_gt_next = std::move(x); g_gt_next_ready = true; g_gt_next_tune = t; g_gt_next_tune_on = t_on; }
    else {
        g_ghost = std::move(x); g_gt_next_ready = false;
        if (t_on) { const int i = g_tune_i == 0 ? 1 : 0; g_tune[i] = t; g_tune_i = i; } else g_tune_i = -1;
    }
    g_slot = jsp_ghost_gt_slot(); g_gt_armed = true; g_ghost_play_on = 1;
    return true;
}
extern "C++" bool jsp_ghost_gt_arm(const char* path, const char* house, int level, std::string* why)
{
    return jsp_ghost_gt_arm(path, house, level, why, nullptr);
}
// The player's edits, live (design 10: a change in practice and drills applies at the next decision; a ghost match asks to restart first,
// lane 4). nullptr or tune->on == false = the plain ghost. Clamped against the ghost in play (the ban cap). Kept for the next fights until
// changed or a new arm.
extern "C++" void jsp_ghost_gt_tune(const jgh::Tune* tune)
{
    if (tune && tune->on) {
        const int i = g_tune_i == 0 ? 1 : 0;
        g_tune[i] = *tune; jgh::tune_clamp(&g_tune[i], g_ghost); g_tune_i = i;
    } else g_tune_i = -1;
    if (g_gt_next_ready) { g_gt_next_tune_on = tune && tune->on; if (g_gt_next_tune_on) { g_gt_next_tune = *tune; jgh::tune_clamp(&g_gt_next_tune, g_gt_next); } }
    if (g.on) g.pol.set_tune(tune_ptr());
    std::printf("[ghost] GT0: edits %s\n", tune_ptr() ? jgh::tune_summary(*tune_ptr()).c_str() : "off"); std::fflush(stdout);
}
// The drill filter (lane 4's drills): the ghost answers only in that situation and holds outside it. nullptr / off = none.
extern "C++" void jsp_ghost_gt_filter(const jgh::Filter* f)
{
    if (f && f->on) { const int i = g_filter_i == 0 ? 1 : 0; g_filter[i] = *f; g_filter_i = i; } else g_filter_i = -1;
    if (g.on) g.pol.set_filter(filter_ptr());
}
// The tune in play (nullptr none), for the preview's "with your edits" column (jgh::entry_weights / tuned_ladder with the same tune)
extern "C++" const jgh::Tune* jsp_ghost_gt_tune_now(void) { return tune_ptr(); }
// Ghost mode off: the slot goes back to the game's CPU at once.
extern "C" void jsp_ghost_gt_disarm(const char* why)
{
    if (!g_gt_armed) return;
    if (g.on || g.flipped) release(why ? why : "ghost mode off");
    g.refused = false; g.have_o = false;
    g_gt_armed = false; g_gt_next_ready = false; g_gt_next_tune_on = false; g_filter_i = -1;
    if (!g_env_play) g_ghost_play_on = 0;
    jsp_ghost_rec_runtime(g_ghost_play_on, -1);
    std::printf("[ghost] GT0: ghost mode off (%s)\n", why ? why : ""); std::fflush(stdout);
}
// The level, live (the fight in play too)
extern "C" void jsp_ghost_gt_level(int level)
{
    if (level < 1 || level > 4) return;
    g_level = level;
    if (g.on) g.pol.set_level(level);
    std::printf("[ghost] GT0: level %d\n", level); std::fflush(stdout);
}
extern "C" int jsp_ghost_gt_live(void) { return g.on ? 1 : 0; }
extern "C" int jsp_ghost_gt_level_now(void) { return g_level; }
// The ghost in play (or armed), its house ghost, the last situation and the fight's numbers. false: no ghost fight has a situation yet.
extern "C++" bool jsp_ghost_gt_now(const jgh::Ghost** gh, const jgh::Ghost** house, jgh::Obs* me, jgh::Obs* opp, int32_t* vg, int* prev, jgh::Stats* st)
{
    *gh = &g_ghost; *house = (g_have_house && g_house.character == g_ghost.character) ? &g_house : nullptr;
    *st = g.on ? g.pol.stats() : g_gt_last;
    if (!g.on || !g.have_o) return false;
    *me = g.me_o; *opp = g.op_o; *vg = g.vg_o; *prev = g.pol.prev_cls();
    return true;
}
// GT1 (lane gt0, the after-match panel): a copy of the action the ghost plays now; false = none (the CPU fills in, hit-stun, not on)
extern "C++" bool jsp_ghost_gt_act(jgh::Action* out)
{
    const jgh::Action* a = g.on ? g.pol.now_action() : nullptr;
    if (!a) return false;
    *out = *a;
    return true;
}
// The fight was restarted by the game's Restart (no reload, so the recorder's fight span may stay open): the ghost begins this match
// afresh (new policy, new seed, the armed ghost and level). 0 = no ghost armed.
extern "C" int jsp_ghost_gt_begin(void)
{
    if (!g_gt_armed) return 0;
    if (g.on || g.flipped) release("the match was restarted");
    // FIX (run g2): before the span is open (the recorder had been off) the ghost starts with it, at its first row (jsp_ghost_play_row's
    // "opened"); starting here would be closed again at once by the not-yet-open span
    if (!jsp_ghost_rec_span_open()) return 0;
    start(g.fight + 1000u);   // a fresh seed for the restarted match (the fight number only feeds the seed and the log)
    g.still = 0; g.moved = false;
    return g.on ? 1 : 0;
}
