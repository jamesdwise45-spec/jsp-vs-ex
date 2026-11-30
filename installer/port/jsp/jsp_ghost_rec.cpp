/* ENHANCEMENT (opt-in, off by default): the ghost CPU recorder, Phase 0. With JSP_GHOST_RECORD=1, every OFFLINE fight is written to
 * run/ghost_rec/<date>-<time>_<chars>.csv, one row per fight tick: Player 1's pad (the feed CSV columns) and every fighter's state.
 * Format, switch and gate: jsp_ghost_rec.h (pure, host-tested by installer/tools/ghost_rec_test.cpp). The field map and how each field
 * was verified: the ghost notes (STATE_MAP.md).
 *
 * Read only: nothing here writes guest memory. The one write is the TEST feed (JSP_GHOST_FEED=<csv>, honoured only while a recording
 * runs, so only offline): Player 1's pad of tick t is replaced by row t of the file (the pad the game reads, host side).
 *
 * Fed from jsp_game.cpp:
 *   jsp_ghost_rec_icall  the indirect-call hook, only while g_ghost_rec_on: the fight HUD's health getter 0x00085CEC (r3 = a fighter's
 *                        health object, every fighter every frame), a fighter entering a state 0x0004296C (r3 = the state; +4 the
 *                        fighter's battle unit, +0x34 its action entry, *entry = the action id) and a motion start 0x00029E04
 *                        (r3 = the motion object = health object + 0x3C, r4 = the motion id).
 *   jsp_ghost_rec_pad    the end of the port 0 pad filter: one call per pad read = one game frame (the game polls once per frame).
 * Cost when off: g_ghost_rec_on is 0, the hooks are never called. When on: a few guest reads and one short row per frame. */
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#endif
#include "ppu_recomp.h"
#include "jsp_region.h"
#include "jsp_ghost_rec.h"

extern "C" int jsp_setting_get(const char* key, char* out, int n);   // jsp_settings.cpp
extern "C" int jsp_session_on(void);                                  // jsp_game.cpp: a rollback run, a running session or a re-run tick
extern "C" int jsp_training_fight_scene(void);                        // jsp_game.cpp: the fight HUD is up
extern "C" int jsp_ghost_p1_can_move(void);                           // jsp_game.cpp: Player 1 entered its first state (intros over)
extern "C" int jsp_ghost_stage(void);                                 // jsp_game.cpp: Stage Select's chosen stage (+0x6C), -1 unknown
extern "C" int jsp_ghost_time_limit(void);                            // jsp_game.cpp: Stage Select's time limit (s, 0 unlimited), -1
extern "C" uint32_t jsp_net_build_word(void);                         // jsp_net_game.cpp

extern "C" uint32_t jsp_ghost_mode_vt(void);   // below: the battle mode object's class (0 none), for the ghost's mode allow-list
extern "C" volatile int g_ghost_rec_on = 0;   // the notes and the per-frame read run (recording, or a ghost playing: jsp_ghost.cpp)
// jsp_ghost.cpp (Phase 1, JSP_GHOST_PLAY): the ghost driver is fed the same rows the recorder writes
extern "C" int jsp_ghost_play_install(void);
extern "C" volatile int g_ghost_play_on;
extern "C" void jsp_ghost_play_icall(uint32_t target, const uint64_t* gpr);
void jsp_ghost_play_row(const jgr::Row& r, bool live, bool opened, bool closed, uint32_t fight_no);
extern "C" int jsp_ghost_play_pad0(uint16_t* b, uint16_t* lx, uint16_t* ly);

namespace {

constexpr uint32_t kToc = 0x008D3888u;
constexpr uint32_t kHealthVt = 0x00875198u;
constexpr uint32_t kOnlineVt = 0x00878A70u;   // the online battle mode (Friendly / Rank Match); offline modes have other classes
constexpr uint32_t kSetup = 0x009540E4u;

bool plausible(uint32_t p) { return p >= 0x10000u && p < 0xF0000000u && !(p & 3u); }
float fget(uint32_t ea) { union { uint32_t u; float f; } c; c.u = vm_read32(ea); return c.f; }
uint32_t setup_field(int slot, uint32_t off) { return kSetup + 0x2Cu * (uint32_t)slot + off; }

// the battle mode object: S = *(*(TOC - 0x3F9C)), X = *S, Y = *(X + 0x58), mode = *(Y + 0x28) (jsp_net_native_fight.cpp mode_obj)
uint32_t mode_vt()
{
    uint32_t p = vm_read32(kToc - 0x3F9Cu); if (!plausible(p)) return 0;
    const uint32_t s = vm_read32(p); if (!plausible(s)) return 0;
    const uint32_t x = vm_read32(s); if (!plausible(x)) return 0;
    const uint32_t y = vm_read32(x + 0x58u); if (!plausible(y)) return 0;
    const uint32_t m = vm_read32(y + 0x28u); if (!plausible(m)) return 0;
    return vm_read32(m);
}

std::mutex g_mu;            // the hook's notes (game threads) against the pad read (main thread)
std::atomic<uint32_t> g_timer_obj{0};   // the timer HUD part of this fight (0 = not seen yet)
constexpr uint32_t kTimerVt = 0x00879000u + 0x1160u;   // 0x0087A160: the HUD part that shows the fight timer, +0x2C = seconds left
bool g_log = false;   // JSP_GHOST_LOG=1: the first objects of each kind seen, for the field map's checks
std::vector<uint32_t> g_health;   // health objects the HUD read in this fight, first-seen order
std::vector<std::pair<uint32_t, int32_t>> g_mot;   // motion object -> last motion id
// A fighter's state object (r3 of 0x0004296C, one per fighter): its action entry at +0x34. Its +4 is NOT the battle unit (p0check: 0, 1, 4, 5
// for units 0, 2, 1, 3), so the fighter is found by address: the state object sits after its fighter's owner object (see owner_of_state).
struct StateSeen { uint32_t st; int32_t act; int slot; };   // slot -2 = not resolved yet, -1 = not a fighter's
std::vector<StateSeen> g_state;
std::vector<uint32_t> g_pads;   // format 2: the fighters' pad objects (vtable 0x00875858; +0x14 battle unit, +0x1EC the input block)
bool g_keycfg_done = false;     // this fight's "# keyconfig" line is written
constexpr uint32_t kPadVt = 0x00875858u;
bool pad_getter(uint32_t t)
{
    return t == 0x0009D5ACu || t == 0x0009D680u || t == 0x0009D6A8u || t == 0x0009D6D0u || t == 0x0009D6D8u || t == 0x0009D728u || t == 0x0009D750u;
}

FILE* g_f = nullptr;
std::string g_path;
jgr::Span g_span(45);
uint32_t g_tick = 0;
std::vector<jgr::Pad> g_feed; size_t g_feed_i = 0; bool g_feed_said = false;
bool g_dropped = false;     // this fight's recording was dropped (the gate closed during it)
bool g_rec_write = false;   // JSP_GHOST_RECORD=1: rows go to a file (else only to the ghost)
// review G3: a fight played with a gameplay test switch (gt0's knobs, the P1 test layout) is never ghost training data
bool test_knobs_on()
{
    static const bool on = [] {
        const char* a = std::getenv("JSP_GT_TEST_LOWHP"); const char* b = std::getenv("JSP_GT_TEST_TIME"); const char* c = std::getenv("JSP_GHOST_SLOT");
        return (a && a[0] && a[0] != '0') || (b && b[0]) || (c && c[0] && std::strcmp(c, "2") != 0);
    }();
    return on;
}
uint32_t g_fight_no = 0;    // fights opened since start-up

}  // namespace

extern "C" void jsp_ghost_rec_icall(uint32_t target, const uint64_t* gpr)
{
    if (g_ghost_play_on) jsp_ghost_play_icall(target, gpr);   // the ghost's pad objects and cameras
    if (!g_timer_obj) {   // the fight timer's HUD part (class 0x0087A160): its update (vtable slot 0x10) and draw (0x14) get r3 = itself
        static const uint32_t upd = vm_read32(vm_read32(kTimerVt + 0x10)), drw = vm_read32(vm_read32(kTimerVt + 0x14));
        if (target == upd || target == drw) { const uint32_t o = (uint32_t)gpr[3]; if (plausible(o) && vm_read32(o) == kTimerVt) g_timer_obj = o; }
    }
    if (pad_getter(target)) {   // format 2: the fighters' pad objects (read only)
        const uint32_t o = (uint32_t)gpr[3];
        if (!plausible(o) || vm_read32(o) != kPadVt) return;
        std::lock_guard<std::mutex> lk(g_mu);
        for (uint32_t p : g_pads) if (p == o) return;
        if (g_pads.size() < 8) g_pads.push_back(o);
        return;
    }
    if (target == 0x00085CECu) {
        const uint32_t o = (uint32_t)gpr[3];
        if (!plausible(o) || vm_read32(o) != kHealthVt) return;
        std::lock_guard<std::mutex> lk(g_mu);
        for (uint32_t h : g_health) if (h == o) return;
        if (g_health.size() < 8) g_health.push_back(o);
        if (g_log) { std::printf("[ghost] health object %08X unit %u team %u char %u owner %08X (vt %08X) motion obj %08X\n", o, vm_read32(o + 0x18), vm_read32(o + 0x14),
                                 vm_read32(o + 0x28), vm_read32(o + 8), vm_read32(vm_read32(o + 8)), vm_read32(o + 0x3C)); std::fflush(stdout); }
    } else if (target == 0x0004296Cu) {
        const uint32_t st = (uint32_t)gpr[3];
        if (!plausible(st)) return;
        const uint32_t e = vm_read32(st + 0x34);
        if (!plausible(e)) return;
        const int32_t act = (int32_t)vm_read32(e);
        std::lock_guard<std::mutex> lk(g_mu);
        for (auto& s : g_state) if (s.st == st) { s.act = act; return; }
        if (g_state.size() < 32) g_state.push_back(StateSeen{ st, act, -2 });
    } else if (target == 0x00029E04u) {
        const uint32_t o = (uint32_t)gpr[3];
        std::lock_guard<std::mutex> lk(g_mu);
        for (auto& m : g_mot) if (m.first == o) { m.second = (int32_t)(uint32_t)gpr[4]; return; }
        if (g_mot.size() < 32) g_mot.push_back({ o, (int32_t)(uint32_t)gpr[4] });
        if (g_log) { std::printf("[ghost] motion object %08X first motion %u\n", o, (uint32_t)gpr[4]); std::fflush(stdout); }
    }
}

namespace {

constexpr uint32_t kOwnerVt = 0x00876538u;   // a fighter's owner object (*(health + 8))
constexpr uint32_t kStateSpan = 0x10000u;    // p0check: a state object sat 0x1A0..0x3870 bytes after its fighter's owner object
constexpr uint32_t kBurstMgrP = 0x00952198u; // the Victory Burst manager (feat_training_opts.cpp): +0x128 team 0, +0x12C team 1, full 7500

// battle unit -> setup slot: unit 0 Player 1 (slot 0), unit 1 the other team's first (slot 2), unit 2 Player 1's partner (slot 1), unit 3 slot 3
int slot_of_unit(uint32_t u) { return u == 0 ? 0 : u == 1 ? 2 : u == 2 ? 1 : u == 3 ? 3 : -1; }

// One tick's state, read only. Each fighter from its health object H (the HUD read it this fight; class 0x00875198):
//   H+0x18 battle unit, H+0x28 character, H+0x90 health, +0x94 recoverable, +0x98 max, +0x9C Stamina, +0xA0 Stamina max,
//   H+0x08 the owner object O (class 0x00876538): O+0x130 x, y, z; O+0x164 yaw (radians).
void read_state(jgr::Row* r)
{
    uint32_t hs[8]; int nh = 0; std::vector<std::pair<uint32_t, int32_t>> mots;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        for (uint32_t h : g_health) if (nh < 8) hs[nh++] = h;
        mots = g_mot;
    }
    uint32_t own[jgr::kFighters] = { 0, 0, 0, 0 };   // the owner object of each slot this tick (0 = none)
    for (int i = 0; i < nh; i++) {
        const uint32_t h = hs[i];
        if (vm_read32(h) != kHealthVt) continue;
        const uint32_t unit = vm_read32(h + 0x18);
        const int slot = slot_of_unit(unit);
        if (slot < 0 || vm_read32(setup_field(slot, 0x08)) == 2 || vm_read32(h + 0x28) != vm_read32(setup_field(slot, 0x0C))) continue;
        const uint32_t o = vm_read32(h + 8);
        if (!plausible(o) || vm_read32(o) != kOwnerVt) continue;
        jgr::Fighter& f = r->f[slot];
        f.ok = true;
        f.x = fget(o + 0x130); f.y = fget(o + 0x134); f.z = fget(o + 0x138);
        f.yaw = jgr::yaw_from_rad(fget(o + 0x164));
        f.hp = (int32_t)vm_read32(h + 0x90); f.hp_rec = (int32_t)vm_read32(h + 0x94); f.hp_max = (int32_t)vm_read32(h + 0x98);
        f.st = (int32_t)vm_read32(h + 0x9C); f.st_max = (int32_t)vm_read32(h + 0xA0);
        own[slot] = o;
        const uint32_t mo = vm_read32(h + 0x3C);
        for (const auto& m : mots) if (m.first == mo || m.first == h + 0x3C) { f.mot = m.second; break; }
    }
    {   // actions: each state object belongs to the fighter whose owner object is the nearest one below it (within kStateSpan)
        bool all_known = true;
        for (int k = 0; k < jgr::kFighters; k++) if (vm_read32(setup_field(k, 0x08)) != 2 && !own[k]) all_known = false;
        std::lock_guard<std::mutex> lk(g_mu);
        for (auto& s : g_state) {
            if (s.slot == -2) {
                int best = -1; uint32_t bd = kStateSpan;
                for (int k = 0; k < jgr::kFighters; k++) if (own[k] && s.st > own[k] && s.st - own[k] < bd) { bd = s.st - own[k]; best = k; }
                if (!all_known) continue;   // resolved only once every fighter of the fight is known (a partial list could pick the wrong one)
                s.slot = best;
                if (g_log) { std::printf("[ghost] state object %08X +4 %u -> slot %d (owner %+d bytes below)\n", s.st, vm_read32(s.st + 4), best, best >= 0 ? (int)bd : 0); std::fflush(stdout); }
            }
            if (s.slot >= 0 && r->f[s.slot].ok) r->f[s.slot].act = s.act;
        }
    }
    {   // the timer: seconds left, only in a fight with a time limit (Stage Select's +0x78 > 0); an unlimited fight stays -1
        const uint32_t to = g_timer_obj.load();
        if (to && vm_read32(to) == kTimerVt && jsp_ghost_time_limit() > 0) { const int32_t v = (int32_t)vm_read32(to + 0x2C); if (v >= 0 && v <= 9999) r->timer = v; }
        else if (to && vm_read32(to) != kTimerVt) g_timer_obj = 0;
    }
    const uint32_t bm = vm_read32(kBurstMgrP);
    if (plausible(bm)) { r->vg[0] = (int32_t)vm_read32(bm + 0x128); r->vg[1] = (int32_t)vm_read32(bm + 0x12C); }
    {   // format 2: each fighter's mapped action word (its pad object's input block +0x18 = pad +0x204, under the mask +0x214). It is the
        // word the game made from that fighter's driver (pad + key config, or the AI), so a ghost built from it is keymap-proof.
        std::vector<uint32_t> pads; { std::lock_guard<std::mutex> lk(g_mu); pads = g_pads; }
        for (uint32_t p : pads) {
            if (vm_read32(p) != kPadVt) continue;
            const int slot = slot_of_unit(vm_read32(p + 0x14));
            const uint32_t o = vm_read32(p + 0x08);
            if (slot < 0 || !r->f[slot].ok || !plausible(o) || vm_read32(o) != kOwnerVt) continue;
            r->f[slot].aw = (int64_t)(vm_read32(p + 0x204) & vm_read32(p + 0x214));
        }
    }
}

std::string run_dir()   // the folder of the game's run files (the exe's folder + \run, as the other logs)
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

void load_feed()   // TEST: JSP_GHOST_FEED=<csv> (feed format: tick,buttons,lx,ly,rx,ry,connected), one row per recorded tick
{
    g_feed.clear(); g_feed_i = 0; g_feed_said = false;
    char fp[400] = {};
    if (!jsp_setting_get(jgr::kFeedKey, fp, sizeof fp) || !fp[0]) return;
    if (FILE* fi = std::fopen(fp, "rb")) {
        char line[512];
        while (std::fgets(line, sizeof line, fi)) {
            if (line[0] < '0' || line[0] > '9') continue;
            unsigned t = 0, bt = 0, lx = 128, ly = 128, rx = 128, ry = 128, cn = 1;
            if (std::sscanf(line, "%u,%u,%u,%u,%u,%u,%u", &t, &bt, &lx, &ly, &rx, &ry, &cn) < 6) continue;
            jgr::Pad p; p.buttons = (uint16_t)bt; p.lx = (uint8_t)lx; p.ly = (uint8_t)ly; p.rx = (uint8_t)rx; p.ry = (uint8_t)ry; p.connected = cn != 0;
            g_feed.push_back(p);
        }
        std::fclose(fi);
    }
    std::printf("[ghost] TEST feed: %zu rows from %s drive Player 1 in this recorded fight\n", g_feed.size(), fp); std::fflush(stdout);
}

bool g_write_err = false;   // a write, flush or close of this recording failed (a full disk): the file is deleted, never kept cut off

void close_file(const char* why)
{
    if (!g_f) return;
    jgr::flush(g_f, &g_write_err);
    if (std::fclose(g_f) != 0) g_write_err = true;
    g_f = nullptr;
    if (g_write_err) { std::remove(g_path.c_str()); std::printf("[ghost] recording INCOMPLETE (a write failed, disk full?) and deleted (%s) at tick %u: %s\n", why, g_tick, g_path.c_str()); }
    else if (g_dropped) { std::remove(g_path.c_str()); std::printf("[ghost] recording dropped (%s): %s\n", why, g_path.c_str()); }
    else std::printf("[ghost] recording closed (%s): %u ticks, %s\n", why, g_tick, g_path.c_str());
    std::fflush(stdout);
}

bool disk_has_room(const std::string& dir)   // at least kMinFreeMB free on the recordings' drive (a fight minute is about 1 MB)
{
#ifdef _WIN32
    ULARGE_INTEGER fr;
    if (GetDiskFreeSpaceExA(dir.c_str(), &fr, nullptr, nullptr)) return fr.QuadPart >= jgr::kMinFreeMB * 1024ull * 1024ull;
#endif
    (void)dir; return true;
}

void open_file()
{
    jgr::Meta m;
    char b[32];
    std::snprintf(b, sizeof b, "%08x", jsp_net_build_word()); m.build = b;
    const std::time_t now = std::time(nullptr); std::tm lt{};
#ifdef _WIN32
    localtime_s(&lt, &now);
#else
    localtime_r(&now, &lt);
#endif
    std::strftime(b, sizeof b, "%Y%m%d-%H%M%S", &lt); m.date = b;
    m.stage = jsp_ghost_stage(); m.time_limit = jsp_ghost_time_limit();
    for (int k = 0; k < jgr::kFighters; k++) {
        if (vm_read32(setup_field(k, 0x08)) == 2) continue;   // +0x08 = 2: the slot is not in the fight
        m.chars[k] = (int)vm_read32(setup_field(k, 0x0C)); m.ctl[k] = (int)vm_read32(setup_field(k, 0x00)); m.team[k] = (int)vm_read32(setup_field(k, 0x10));
    }
    {   // format 2: player tags of the pad-driven slots: Player 1 is slot 0; in a local 2 Players fight Player 2 is the other team's pad slot
        char nm[64] = {};
        if (m.ctl[0] == 0 && jsp_setting_get("JSP_GHOST_NAME_P1", nm, sizeof nm)) m.names[0] = jgr::clean_name(nm);
        for (int k = 1; k < jgr::kFighters; k++)
            if (m.ctl[k] == 0 && m.team[k] != m.team[0]) { char n2[64] = {}; if (jsp_setting_get("JSP_GHOST_NAME_P2", n2, sizeof n2)) m.names[k] = jgr::clean_name(n2); break; }
    }
    const std::string dir = run_dir() + "\\ghost_rec";
#ifdef _WIN32
    _mkdir(run_dir().c_str()); _mkdir(dir.c_str());
#endif
    g_path = dir + "\\" + jgr::file_name(m);
    g_write_err = false;
    if (!disk_has_room(dir)) { std::printf("[ghost] under %u MB free on the recordings' drive: no recording of this fight\n", (unsigned)jgr::kMinFreeMB); std::fflush(stdout); return; }
    g_f = std::fopen(g_path.c_str(), "wb");
    if (!g_f) { std::printf("[ghost] cannot write %s: no recording\n", g_path.c_str()); std::fflush(stdout); return; }
    static char buf[1 << 16];
    std::setvbuf(g_f, buf, _IOFBF, sizeof buf);
    const std::string h = jgr::header(m);
    jgr::put(g_f, h.data(), h.size(), &g_write_err);
    g_dropped = false;
    std::printf("[ghost] recording %s\n", g_path.c_str()); std::fflush(stdout);
    load_feed();
}

}  // namespace

extern "C" void jsp_ghost_rec_install(void)
{
    char v[16] = {};
    const bool on = jgr::key_on(jsp_setting_get(jgr::kKey, v, sizeof v) ? v : nullptr);
    char pv[8] = {};
    const bool play = jsp_setting_get("JSP_GHOST_PLAY", pv, sizeof pv) && pv[0];
    if (!on && !play) return;
    if (!jsp_game_is_us()) { std::printf("[ghost] recorder / ghost: " JSP_NOT_THIS_DISC "\n"); std::fflush(stdout); return; }
    char lg[8] = {}; g_log = jsp_setting_get("JSP_GHOST_LOG", lg, sizeof lg) && lg[0] == '1';
    const bool ghost = play && jsp_ghost_play_install();
    if (!on && !ghost) return;
    g_rec_write = on;
    g_ghost_rec_on = 1;
    if (on) { std::printf("[ghost] recorder on (JSP_GHOST_RECORD=1): offline fights go to %s\\ghost_rec\n", run_dir().c_str()); std::fflush(stdout); }
}

extern "C" uint32_t jsp_ghost_mode_vt(void) { return mode_vt(); }

// GT0 (feat_ghost_training.cpp, jsp_ghost.cpp): turned on and off from the Training menu while the game runs. play_on: a ghost is armed
// (1) or not (0); record_on: "Record my fights" (1 on, 0 off, -1 unchanged). The per-frame read runs while either is on. A recording
// turned off in a fight is closed there (kept, like any finished one); one turned on starts with the next fight. 0 = not this disc.
extern "C" int jsp_ghost_rec_runtime(int play_on, int record_on)
{
    if (!jsp_game_is_us()) return 0;
    static int play = 0;
    if (play_on >= 0) play = play_on;
    if (record_on == 0 && g_rec_write) { g_rec_write = false; if (g_f) close_file("recording turned off in the Training menu"); }
    else if (record_on == 1 && !g_rec_write) { g_rec_write = true; std::printf("[ghost] recorder on (Training menu): offline fights go to %s\\ghost_rec from the next fight\n", run_dir().c_str()); std::fflush(stdout); }
    g_ghost_rec_on = (play || g_rec_write || g_ghost_play_on) ? 1 : 0;
    return 1;
}
extern "C" int jsp_ghost_rec_writing(void) { return g_rec_write ? 1 : 0; }
// GT0 (jsp_ghost.cpp jsp_ghost_gt_begin): the recorder's fight span is open (a fight is going on that the ghost can join now)
extern "C" int jsp_ghost_rec_span_open(void) { return g_span.open() ? 1 : 0; }
// format 2: the recorded slot's key table (its pad's input block +0x2F4 = pad +0x4E0, 29 words), as a '#' line once per fight
static void write_keyconfig(int local_slot)
{
    if (g_keycfg_done || !g_f) return;
    std::vector<uint32_t> pads; { std::lock_guard<std::mutex> lk(g_mu); pads = g_pads; }
    for (uint32_t p : pads) {
        if (vm_read32(p) != kPadVt || slot_of_unit(vm_read32(p + 0x14)) != local_slot || vm_read32(p + 0x1FC) != 1) continue;
        uint32_t t[29]; for (int i = 0; i < 29; i++) t[i] = vm_read32(p + 0x4E0 + 4u * (uint32_t)i);
        const std::string line = jgr::keyconfig_line(t, 29);
        jgr::put(g_f, line.data(), line.size(), &g_write_err);
        g_keycfg_done = true;
        return;
    }
}

// Port 0's pad read, after every other filter: the pad the game reads this frame.
extern "C" void jsp_ghost_rec_pad(uint16_t* b, uint16_t* lx, uint16_t* ly, uint16_t rx, uint16_t ry)
{
    const uint32_t vt = mode_vt();
    const bool gate = jgr::gate(true, jsp_session_on() != 0, vt == kOnlineVt, vt != 0 && vt != kOnlineVt);
    const bool fight = jsp_training_fight_scene() != 0 && jsp_ghost_p1_can_move() != 0 && vm_read32(0x0094DEC4u) >= 0xBu;
    if (!gate && g_span.open()) { if (g_f) { g_dropped = true; close_file("an online or rollback session"); } g_span.reset(); if (g_ghost_play_on) jsp_ghost_play_row(jgr::Row(), false, false, true, g_fight_no); }
    bool opened = false;
    switch (g_span.step(fight && gate)) {
    case jgr::Span::Ev::Open:
        { std::lock_guard<std::mutex> lk(g_mu); g_health.clear(); g_mot.clear(); g_state.clear(); g_pads.clear(); }
        g_keycfg_done = false;
        g_timer_obj = 0; g_tick = 0; g_fight_no++; opened = true;
        if (g_rec_write && !test_knobs_on()) open_file();
        else if (g_rec_write) { std::printf("[ghost] recorder: this fight is not recorded (a gameplay test switch is set: JSP_GT_TEST_LOWHP / JSP_GT_TEST_TIME / JSP_GHOST_SLOT)\n"); std::fflush(stdout); }
        break;
    case jgr::Span::Ev::Close: close_file("fight over"); if (g_ghost_play_on) jsp_ghost_play_row(jgr::Row(), false, false, true, g_fight_no); return;
    default: break;
    }
    if (!g_span.open() || !fight || !gate) { if (g_ghost_play_on) jsp_ghost_play_row(jgr::Row(), false, false, !gate || !g_span.open(), g_fight_no); return; }
    if (g_f && !g_feed.empty()) {   // TEST: the fed row replaces Player 1's pad (offline only: g_f exists only past the gate)
        if (g_feed_i < g_feed.size()) { const jgr::Pad& p = g_feed[g_feed_i++]; *b = p.buttons; *lx = p.lx; *ly = p.ly; rx = p.rx; ry = p.ry; }
        else if (!g_feed_said) { g_feed_said = true; std::printf("[ghost] TEST feed ended at tick %u: the pad again\n", g_tick); std::fflush(stdout); }
    }
    jgr::Row r;
    r.tick = g_tick++;
    r.pad.buttons = *b; r.pad.lx = (uint8_t)*lx; r.pad.ly = (uint8_t)*ly; r.pad.rx = (uint8_t)rx; r.pad.ry = (uint8_t)ry; r.pad.connected = true;
    read_state(&r);
    if (g_ghost_play_on) {
        jsp_ghost_play_row(r, true, opened, false, g_fight_no);   // the ghost plays its slot from the same row
        if (jsp_ghost_play_pad0(b, lx, ly)) { r.pad.buttons = *b; r.pad.lx = (uint8_t)*lx; r.pad.ly = (uint8_t)*ly; }   // slot-0 test mode: the row keeps the ghost's pad
    }
    if (!g_f) return;
    write_keyconfig(0);   // Player 1's (the recorded pad's) key table, once its pad object is known
    char line[1024];
    const int n = jgr::format_row(r, line, sizeof line);
    if (n > 0) jgr::put(g_f, line, (size_t)n, &g_write_err);
    if (g_tick % 30 == 0) jgr::flush(g_f, &g_write_err);   // about once a second: a crash or a kill loses at most a second
    if (g_write_err) { close_file("a write failed"); return; }   // deleted and logged; the next fight tries again
}
