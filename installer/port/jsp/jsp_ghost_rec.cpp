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
// format 3: the combo gauges over the characters (class 0x00879DA0: +0x3EC up, +0x3F0 hit count; jsp_train_readout.h) and the damage each
// fighter took since the last row (the apply-damage virtual call 0x00085B84: r3 its health object, r4 the damage to +0x90)
constexpr uint32_t kGaugeVt = 0x00879DA0u;
std::vector<uint32_t> g_gauges;
int32_t g_dmg[jgr::kFighters] = { 0, 0, 0, 0 };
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
    if (target == 0x00085B84u) {   // format 3: a hit (read only: the call runs as always)
        const uint32_t h = (uint32_t)gpr[3];
        if (!plausible(h) || vm_read32(h) != kHealthVt) return;
        const uint32_t u = vm_read32(h + 0x18);
        const int slot = u == 0 ? 0 : u == 1 ? 2 : u == 2 ? 1 : u == 3 ? 3 : -1;
        const int32_t d = (int32_t)(uint32_t)gpr[4];
        if (slot >= 0 && d > 0) { std::lock_guard<std::mutex> lk(g_mu); g_dmg[slot] += d; }
        return;
    }
    {   // format 3: the combo gauges (their update, vtable slot 0x10, gets r3 = the gauge)
        static const uint32_t gupd = vm_read32(vm_read32(kGaugeVt + 0x10));
        if (target == gupd) {
            const uint32_t o = (uint32_t)gpr[3];
            if (!plausible(o) || vm_read32(o) != kGaugeVt) return;
            std::lock_guard<std::mutex> lk(g_mu);
            for (uint32_t x : g_gauges) if (x == o) return;
            if (g_gauges.size() < 8) g_gauges.push_back(o);
            return;
        }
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
int slot_of_unit(uint32_t u) { return jgr::slot_of_unit(u); }

// One tick's state, read only. Each fighter from its health object H (the HUD read it this fight; class 0x00875198):
//   H+0x18 battle unit, H+0x28 character, H+0x90 health, +0x94 recoverable, +0x98 max, +0x9C Stamina, +0xA0 Stamina max,
//   H+0x08 the owner object O (class 0x00876538): O+0x130 x, y, z; O+0x164 yaw (radians).
// online: a rollback session's save (jsp_ghost_net_save). The native online fight never reads Free Battle's setup table (jsp_net_game.cpp), so the
// fighters come from their health objects alone, the action id is read from the state object now (the hook's note can be from a tick a rollback undid),
// and the motion id (a host-side note of the motion start, not in guest memory) is written as -1.
void read_state(jgr::Row* r, bool online = false, int32_t* chars = nullptr)
{
    uint32_t hs[8]; int nh = 0; std::vector<std::pair<uint32_t, int32_t>> mots;
    {
        std::lock_guard<std::mutex> lk(g_mu);
        for (uint32_t h : g_health) if (nh < 8) hs[nh++] = h;
        if (!online) mots = g_mot;
    }
    uint32_t own[jgr::kFighters] = { 0, 0, 0, 0 };   // the owner object of each slot this tick (0 = none)
    int nown = 0;
    for (int i = 0; i < nh; i++) {
        const uint32_t h = hs[i];
        if (vm_read32(h) != kHealthVt) continue;
        const uint32_t unit = vm_read32(h + 0x18);
        const int slot = slot_of_unit(unit);
        if (slot < 0) continue;
        if (!online && (vm_read32(setup_field(slot, 0x08)) == 2 || vm_read32(h + 0x28) != vm_read32(setup_field(slot, 0x0C)))) continue;
        if (online && r->f[slot].ok) continue;   // one health object per unit (a stale one of the last fight fails the owner test below)
        const uint32_t o = vm_read32(h + 8);
        if (!plausible(o) || vm_read32(o) != kOwnerVt) continue;
        jgr::Fighter& f = r->f[slot];
        f.ok = true;
        f.x = fget(o + 0x130); f.y = fget(o + 0x134); f.z = fget(o + 0x138);
        f.yaw = jgr::yaw_from_rad(fget(o + 0x164));
        f.hp = (int32_t)vm_read32(h + 0x90); f.hp_rec = (int32_t)vm_read32(h + 0x94); f.hp_max = (int32_t)vm_read32(h + 0x98);
        f.st = (int32_t)vm_read32(h + 0x9C); f.st_max = (int32_t)vm_read32(h + 0xA0);
        own[slot] = o; nown++;
        if (chars) chars[slot] = (int32_t)vm_read32(h + 0x28);
        const uint32_t mo = vm_read32(h + 0x3C);
        for (const auto& m : mots) if (m.first == mo || m.first == h + 0x3C) { f.mot = m.second; break; }
    }
    {   // actions: each state object belongs to the fighter whose owner object is the nearest one below it (within kStateSpan)
        bool all_known = true;
        if (online) all_known = nown >= 2;
        else for (int k = 0; k < jgr::kFighters; k++) if (vm_read32(setup_field(k, 0x08)) != 2 && !own[k]) all_known = false;
        std::lock_guard<std::mutex> lk(g_mu);
        for (auto& s : g_state) {
            if (s.slot == -2) {
                int best = -1; uint32_t bd = kStateSpan;
                for (int k = 0; k < jgr::kFighters; k++) if (own[k] && s.st > own[k] && s.st - own[k] < bd) { bd = s.st - own[k]; best = k; }
                if (!all_known) continue;   // resolved only once every fighter of the fight is known (a partial list could pick the wrong one)
                s.slot = best;
                if (g_log) { std::printf("[ghost] state object %08X +4 %u -> slot %d (owner %+d bytes below)\n", s.st, vm_read32(s.st + 4), best, best >= 0 ? (int)bd : 0); std::fflush(stdout); }
            }
            if (s.slot < 0 || !r->f[s.slot].ok) continue;
            if (!online) { r->f[s.slot].act = s.act; continue; }
            const uint32_t e = vm_read32(s.st + 0x34);   // online: the state's action entry as this tick's memory holds it
            if (plausible(e)) r->f[s.slot].act = (int32_t)vm_read32(e);
        }
    }
    {   // the timer: seconds left, only in a fight with a time limit (Stage Select's +0x78 > 0); an unlimited fight stays -1. Online: whenever the part is up
        const uint32_t to = g_timer_obj.load();
        if (to && vm_read32(to) == kTimerVt && (online || jsp_ghost_time_limit() > 0)) { const int32_t v = (int32_t)vm_read32(to + 0x2C); if (v >= 0 && v <= 9999) r->timer = v; }
        else if (to && vm_read32(to) != kTimerVt) g_timer_obj = 0;
    }
    const uint32_t bm = vm_read32(kBurstMgrP);
    if (plausible(bm)) { r->vg[0] = (int32_t)vm_read32(bm + 0x128); r->vg[1] = (int32_t)vm_read32(bm + 0x12C); }
    {   // format 3: the combo number (guest memory: right for a rollback save too) and, offline, the damage taken since the last row. Online the
        // damage stays -1: the hook's sum counts a re-run tick's hits again (the builder takes the health drop between rows instead)
        std::vector<uint32_t> gs; int32_t dm[jgr::kFighters];
        { std::lock_guard<std::mutex> lk(g_mu); gs = g_gauges; for (int k = 0; k < jgr::kFighters; k++) { dm[k] = g_dmg[k]; g_dmg[k] = 0; } }
        int32_t c = gs.empty() ? -1 : 0;
        for (uint32_t o : gs) if (vm_read32(o) == kGaugeVt && vm_read32(o + 0x3EC) != 0) { const int32_t n = (int32_t)vm_read32(o + 0x3F0); if (n > c && n < 1000) c = n; }
        r->combo = c;
        for (int k = 0; k < jgr::kFighters; k++) if (r->f[k].ok) r->f[k].dmg = online ? -1 : dm[k];
    }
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

// a path's file name (the logs reach support bundles: no folders, so no user names)
std::string base_of(const std::string& p) { const size_t k = p.find_last_of("\\/"); return k == std::string::npos ? p : p.substr(k + 1); }
// <name>.csv.part -> <name>.csv (replacing an old one of that name)
bool finish_part(const std::string& part, const std::string& final_path)
{
#ifdef _WIN32
    return MoveFileExA(part.c_str(), final_path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
#else
    return std::rename(part.c_str(), final_path.c_str()) == 0;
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
    std::printf("[ghost] TEST feed: %zu rows from %s drive Player 1 in this recorded fight\n", g_feed.size(), base_of(fp).c_str()); std::fflush(stdout);
}

bool g_write_err = false;   // a write, flush or close of this recording failed (a full disk): the file is deleted, never kept cut off

void close_file(const char* why)
{
    if (!g_f) return;
    jgr::flush(g_f, &g_write_err);
    if (std::fclose(g_f) != 0) g_write_err = true;
    g_f = nullptr;
    const std::string part = g_path + ".part";   // written as <name>.csv.part, renamed to <name>.csv only once complete
    if (g_write_err) { std::remove(part.c_str()); std::printf("[ghost] recording INCOMPLETE (a write failed, disk full?) and deleted (%s) at tick %u: %s\n", why, g_tick, base_of(g_path).c_str()); }
    else if (g_dropped) { std::remove(part.c_str()); std::printf("[ghost] recording dropped (%s): %s\n", why, base_of(g_path).c_str()); }
    else if (!finish_part(part, g_path)) std::printf("[ghost] recording kept as %s (the rename failed)\n", base_of(part).c_str());
    else std::printf("[ghost] recording closed (%s): %u ticks, %s\n", why, g_tick, base_of(g_path).c_str());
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
    g_f = std::fopen((g_path + ".part").c_str(), "wb");
    if (!g_f) { std::printf("[ghost] cannot write %s: no recording\n", base_of(g_path).c_str()); std::fflush(stdout); return; }
    static char buf[1 << 16];
    std::setvbuf(g_f, buf, _IOFBF, sizeof buf);
    const std::string h = jgr::header(m);
    jgr::put(g_f, h.data(), h.size(), &g_write_err);
    g_dropped = false;
    std::printf("[ghost] recording %s\n", base_of(g_path).c_str()); std::fflush(stdout);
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
    if (on) { std::printf("[ghost] recorder on (JSP_GHOST_RECORD=1): offline fights go to run\\ghost_rec\n"); std::fflush(stdout); }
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
    else if (record_on == 1 && !g_rec_write) { g_rec_write = true; std::printf("[ghost] recorder on (Training menu): offline fights go to run\\ghost_rec from the next fight\n");   // gt0 (review nit): no full path in logs std::fflush(stdout); }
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
        { std::lock_guard<std::mutex> lk(g_mu); g_health.clear(); g_mot.clear(); g_state.clear(); g_pads.clear(); g_gauges.clear(); for (auto& d : g_dmg) d = 0; }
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

// ---- ENHANCEMENT (opt-in, off by default): ONLINE recording of CONFIRMED rollback ticks --------------------------------------------------------------
// On only with JSP_GHOST_RECORD=1 AND JSP_GHOST_RECORD_ONLINE=1 (local settings: neither is a debug switch, so the rollback handshake is unchanged).
// jsp_net_game.cpp calls, all on the main thread at the session's boundary, each behind one session flag of its own (off: nothing is called):
//   jsp_ghost_net_begin    at the session start: this PC's GekkoNet slot, the player count, the peer name argument (unused: always nullptr, review P1)
//   jsp_ghost_net_input    every Advance event (the inputs of every slot, predicted or confirmed: the last delivery of a frame wins)
//   jsp_ghost_net_save     every save (commit or hash_only): the guest memory holds that tick's state. Its row is READ here (guest reads only) and held
//                          in jgr::NetPending until GekkoNet's final frame passes it; only then does it go to the writer thread
//   jsp_ghost_net_rollback a rollback: the held rows above the target are dropped (their re-saves put them again)
//   jsp_ghost_net_end      the session's end: the rows never confirmed are discarded, the files are closed
// Nothing here writes guest memory, and nothing is part of the synced state (no setting is sent, nothing feeds the checksum). The writer thread only
// formats rows and writes files. Files: run/ghost_rec/<date>_<chars>_net.csv from this PC's side and, with 2 players, <date>_<chars>_opp.csv from the
// peer's side (local_slot = the peer's fighter, its pad = the peer's confirmed input, tagged "opponent", never the peer's name: "Opponent side online").
#include <condition_variable>
#include <deque>
#include <thread>

namespace {
namespace gnet {

struct Item { int kind = 0; jgr::NetRow row; };   // kind 0 = a confirmed row, 1 = the session ended
bool g_active = false;          // a session is being recorded (main thread)
jgr::NetPending g_pend;         // main thread
bool g_fight_seen = false;
uint64_t g_saves = 0, g_rows = 0;

// the writer thread is detached and may still run while the process exits: what it shares is allocated once and never destroyed
std::mutex& g_qmu = *new std::mutex; std::condition_variable& g_qcv = *new std::condition_variable; std::deque<Item>& g_q = *new std::deque<Item>;
bool g_th_on = false;
int g_local = -1, g_players = 0; std::string* const g_names = new std::string[jgr::kFighters];   // under g_qmu
constexpr size_t kQueueMax = 20000;   // about 11 minutes of rows the writer has not taken: past that rows are lost and the file is deleted as incomplete
bool g_q_over = false;                // under g_qmu

// ---- the writer thread: no guest access ----
struct Side { FILE* f = nullptr; std::string path; bool err = false; int slot = -1; };
void w_close(Side& s, bool incomplete, uint32_t ticks)
{
    if (!s.f) return;
    jgr::flush(s.f, &s.err);
    if (std::fclose(s.f) != 0) s.err = true;
    s.f = nullptr;
    const std::string part = s.path + ".part";
    if (!s.err && !incomplete && !finish_part(part, s.path)) { std::printf("[ghost] online recording kept as %s (the rename failed)\n", base_of(part).c_str()); std::fflush(stdout); return; }
    if (s.err || incomplete) { std::remove(part.c_str()); std::printf("[ghost] online recording %s and deleted: %s\n", s.err ? "INCOMPLETE (a write failed)" : "incomplete (rows lost)", base_of(s.path).c_str()); }
    else std::printf("[ghost] online recording closed: %u confirmed ticks, %s\n", ticks, base_of(s.path).c_str());
    std::fflush(stdout);
}

void w_open(Side sides[2], const jgr::NetRow& nr, int local, int players, const std::string names[])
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
    m.online = true; m.stage = -1; m.time_limit = -1;   // the online stage and time are not read (Stage Select's object is Free Battle's)
    for (int u = 0; u < jgr::kFighters; u++) {   // from the state (the setup table is Free Battle's): units below the player count are the humans
        const int k = jgr::slot_of_unit((uint32_t)u);
        if (!nr.r.f[k].ok) continue;
        m.chars[k] = nr.chars[k]; m.ctl[k] = u < players ? 0 : 2; m.team[k] = k < 2 ? 0 : 1;
    }
    for (int k = 0; k < jgr::kFighters; k++) m.names[k] = names[k];
    const std::string dir = run_dir() + "\\ghost_rec";
#ifdef _WIN32
    _mkdir(run_dir().c_str()); _mkdir(dir.c_str());
#endif
    const int ls = local >= 0 && local < jgr::kFighters ? jgr::slot_of_unit((uint32_t)local) : -1;
    const int os = (players == 2 && (local == 0 || local == 1)) ? jgr::slot_of_unit((uint32_t)(1 - local)) : -1;
    const int want[2] = { ls, os };
    for (int i = 0; i < 2; i++) {
        Side& s = sides[i]; s = Side();
        if (want[i] < 0 || !nr.r.f[want[i]].ok) continue;
        if (!disk_has_room(dir)) { std::printf("[ghost] under %u MB free on the recordings' drive: no online recording\n", (unsigned)jgr::kMinFreeMB); std::fflush(stdout); continue; }
        jgr::Meta mi = m; mi.local_slot = want[i]; mi.side_opp = i == 1;
        s.slot = want[i];
        std::string fn = jgr::file_name(mi);
        fn = fn.substr(0, fn.size() - 4) + (i ? "_opp.csv" : "_net.csv");
        s.path = dir + "\\" + fn;
        s.f = std::fopen((s.path + ".part").c_str(), "wb");
        if (!s.f) { std::printf("[ghost] cannot write %s: no online recording of this side\n", base_of(s.path).c_str()); std::fflush(stdout); continue; }
        const std::string h = jgr::header(mi);
        jgr::put(s.f, h.data(), h.size(), &s.err);
        std::printf("[ghost] online recording (confirmed ticks only) %s\n", base_of(s.path).c_str()); std::fflush(stdout);
    }
}

void writer()
{
    jgr::Span span(45);
    Side sides[2];
    uint32_t tick = 0; bool lost = false;
    int local = -1, players = 0; std::string names[jgr::kFighters];
    for (;;) {
        Item it;
        {
            std::unique_lock<std::mutex> lk(g_qmu);
            g_qcv.wait(lk, [] { return !g_q.empty(); });
            it = std::move(g_q.front()); g_q.pop_front();
            if (g_q_over) { lost = true; g_q_over = false; }
            local = g_local; players = g_players; for (int k = 0; k < jgr::kFighters; k++) names[k] = g_names[k];
        }
        if (it.kind == 1) { for (Side& s : sides) w_close(s, lost, tick); span.reset(); lost = false; continue; }
        const jgr::NetRow& nr = it.row;
        const jgr::Span::Ev ev = span.step(nr.fight);
        if (ev == jgr::Span::Ev::Close) { for (Side& s : sides) w_close(s, lost, tick); lost = false; continue; }
        if (ev == jgr::Span::Ev::Open) { tick = 0; lost = false; w_open(sides, nr, local, players, names); }
        if (!span.open() || !nr.fight) continue;
        jgr::Row r = nr.r; r.tick = tick++;
        for (Side& s : sides) {
            if (!s.f) continue;
            r.pad = nr.pads[s.slot];
            r.pad.connected = true;
            char line[1024];
            const int n = jgr::format_row(r, line, sizeof line);
            if (n > 0) jgr::put(s.f, line, (size_t)n, &s.err);
            if (tick % 30 == 0) jgr::flush(s.f, &s.err);
            if (s.err) w_close(s, true, tick);
        }
    }
}

void push(Item&& it)
{
    { std::lock_guard<std::mutex> lk(g_qmu); if (g_q.size() >= kQueueMax && it.kind == 0) { g_q_over = true; return; } g_q.push_back(std::move(it)); }
    g_qcv.notify_one();
}

}  // namespace gnet
}  // namespace

// 1 = online recording is switched on (both keys, and the recorder installed), for jsp_net_game.cpp's session flag. Read once.
extern "C" int jsp_ghost_net_on(void)
{
    // review P2: asked at every session start, with the settings as they are now (the Record rows can change during a run)
    char a[8] = {}, b[8] = {};
    const bool rec = jsp_setting_get(jgr::kKey, a, sizeof a) != 0, onl = jsp_setting_get(jgr::kOnlineKey, b, sizeof b) != 0;
    return jgr::net_enabled(rec ? a : nullptr, onl ? b : nullptr, g_ghost_rec_on != 0) ? 1 : 0;
}

extern "C" void jsp_ghost_net_begin(int local_gekko_slot, int players, const char* peer_name)
{
    if (!jsp_ghost_net_on()) return;
    using namespace gnet;
    if (!g_th_on) { std::thread(writer).detach(); g_th_on = true; }   // detached: lives until the process ends (it holds no guest pointer)
    { std::lock_guard<std::mutex> lk(g_mu); g_health.clear(); g_mot.clear(); g_state.clear(); g_pads.clear(); g_gauges.clear(); for (auto& d : g_dmg) d = 0; }
    g_timer_obj = 0;
    g_pend.reset(); g_fight_seen = false; g_saves = g_rows = 0;
    {
        std::lock_guard<std::mutex> lk(g_qmu);
        g_local = local_gekko_slot; g_players = players;
        for (int i = 0; i < jgr::kFighters; ++i) g_names[i].clear();
        char nm[64] = {};
        if (local_gekko_slot >= 0 && local_gekko_slot < jgr::kFighters && jsp_setting_get("JSP_GHOST_NAME_P1", nm, sizeof nm))
            g_names[jgr::slot_of_unit((uint32_t)local_gekko_slot)] = jgr::clean_name(nm);
        if (players == 2 && (local_gekko_slot == 0 || local_gekko_slot == 1))   // privacy (review P1): never the peer's name, a fixed tag
            g_names[jgr::slot_of_unit((uint32_t)(1 - local_gekko_slot))] = jgr::kPeerTag;
        (void)peer_name;
    }
    g_active = true;
    std::printf("[ghost] online recorder armed: slot %d of %d players, confirmed ticks only, %s\n", local_gekko_slot, players, players == 2 ? "both sides" : "this PC's side");
    std::fflush(stdout);
}

// wire8: `players` canonical 8-byte pads (jsi::Pad::pack), GekkoNet slot order
extern "C" void jsp_ghost_net_input(int frame, const uint8_t* wire8, int players)
{
    using namespace gnet;
    if (!g_active || !wire8) return;
    jgr::Pad by_slot[jgr::kFighters];
    for (auto& p : by_slot) p.connected = false;
    for (int p = 0; p < players && p < jgr::kFighters; p++) {
        const uint8_t* b = wire8 + 8 * p;
        jgr::Pad& o = by_slot[jgr::slot_of_unit((uint32_t)p)];
        o.buttons = (uint16_t)(b[0] | (b[1] << 8)); o.lx = b[2]; o.ly = b[3]; o.rx = b[4]; o.ry = b[5]; o.connected = b[6] == 1;
    }
    g_pend.input(frame, by_slot);
}

extern "C" void jsp_ghost_net_save(int frame, int fight_seen, int final_frame)
{
    using namespace gnet;
    if (!g_active) return;
    if (fight_seen && !g_fight_seen) { std::lock_guard<std::mutex> lk(g_mu); g_state.clear(); g_pads.clear(); g_gauges.clear(); }   // the fight's own objects from here
    g_fight_seen = fight_seen != 0;
    jgr::NetRow nr; nr.frame = frame;
    if (g_fight_seen) {
        read_state(&nr.r, true, nr.chars);
        int nok = 0; for (const auto& f : nr.r.f) nok += f.ok;
        nr.fight = nok >= 2 && vm_read32(0x0094DEC4u) >= 0xBu;   // the task count the offline recorder uses (ASSUMPTION: the same in an online fight)
    }
    g_pend.put(nr); g_saves++;
    std::vector<jgr::NetRow> out;
    g_pend.take(final_frame, &out, -1);
    for (auto& r : out) { gnet::Item it; it.kind = 0; it.row = r; push(std::move(it)); g_rows++; }
}

extern "C" void jsp_ghost_net_rollback(int frame) { if (gnet::g_active) gnet::g_pend.drop_after(frame); }

extern "C" void jsp_ghost_net_end(void)
{
    using namespace gnet;
    if (!g_active) return;
    g_active = false;
    std::printf("[ghost] online recorder: %llu saves, %llu confirmed rows to the writer, %zu never confirmed (discarded), %llu dropped as too old\n",
                (unsigned long long)g_saves, (unsigned long long)g_rows, g_pend.pending(), (unsigned long long)g_pend.lost());
    std::fflush(stdout);
    g_pend.reset();
    gnet::Item it; it.kind = 1; push(std::move(it));
}
