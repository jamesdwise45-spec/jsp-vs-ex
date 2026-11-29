// jsp_online_menu.cpp -- ENHANCEMENT (online menus, layout B; JSP_ONLINE_MENU_B=1, OFF by default): the game glue of the port-owned online pages
// (design: D:\jsp-audit\ui\round3\DESIGN-R3.md; model, flow and painter: jsp_online_menu_layout.h, _settings.h, _flow.h, _paint.h, host-tested
// by installer/tools/online_menu_test.cpp).
//
// With the switch on, the game's own online on (PS3_NET_ONLINE) and the US 1.00 build:
//   - Main Menu > Battle Modes > Online Battle (Cross on the game's row 4 while the main list is up and not sliding) opens the hub instead
//     of the game's Online Battle list; the Cross never reaches the game. The hub covers the screen (the overlay layer, composed off the
//     render thread) and owns the pads: every port reads an empty report while it is open, so the main menu behind it stays as it was.
//   - Options > Port Settings > Online opens the new Online Settings page instead of the old one (jsp_port_menu.cpp asks
//     jsp_online_menu_settings_take); Circle saves and goes back to Port Settings.
//   - The hub never plays itself: Ranked Match, Create a Room and Search for a Room close it and hand off to the game's own screens through
//     jsp_net_native.cpp's autopilot (jomb::nav_script; the player's own input takes the pad back at once, 60 s at most). A room from the list,
//     Quick Play's pick and Join with Code set the runtime's join target first (jsp_discord_join_room: the Discord Join path). Leave (Circle,
//     or 180 s without input: JSP_ONLINE_MENU_IDLE_S, 0 = never) closes it on the main list.
//   - The room list is lane G's own request (jrd::poll, from this pad filter while the hub is open: the game's main thread).
// With the switch off (the default) nothing here installs: the pad chain, the overlay and the game's menus are exactly as before.
//
// Threads: the pad filter (the game's thread that reads the pads) feeds the flow and builds the view under g_mu while a page is open; with
// no page open it takes no lock at all (an atomic flag, the gate is the pad thread's own), so a below-normal thread can never hold up the
// game's pad thread in a fight. A loader thread (below
// normal, started at registration) reads the art once (the game's online art and after-match art from the disc copy, menu_font.jmf); ONE
// worker thread (below normal) owns the BackdropCache, paints the view and publishes it (jsp_overlay_begin ... end: one blit, under its own
// lock, never g_mu; with no page open it sleeps until woken, no timer). Before the art is in, an open page shows a dark frame with the spinner and its input does nothing; the same until the
// page is first on screen. Nothing is painted on the render thread.
// Safety (jsp_online_menu_gate.h): a page that closes keeps every held button from the game until it is let go; the hub closes when a drive
// it did not start begins (a Discord Join) or the main list goes away; a hand-off's join target is given up when its drive ends without
// joining; the hand-offs need jsp_net_native.cpp's menu watch (installed whenever JSP_ONLINE_MENU_B=1) and are refused without it.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "ps3emu/ps3types.h"
#include "ppu_recomp.h"
#include "jsp_region.h"
#include "jsp_overlay_api.h"
#include "jsp_online_menu_paint.h"
#include "jsp_online_menu_gate.h"
#include "jsp_online_roomdata.h"
#include "jsp_online_recent.h"
#include "jsp_version_line.h"   // FIX (text review): jpv::parse_version_txt / valid_version, as the main menu's version line reads release.txt

extern "C" const char* ppu_vfs_root;                       // ppu_fs.cpp: the folder holding PS3_GAME
extern "C" int jsp_setting_get(const char* key, char* out, int n);   // jsp_settings.cpp
extern "C" uint32_t jsp_main_menu_obj(void);               // jsp_game.cpp: the main menu object while it is up
extern "C" int jsp_main_list_open(void);                   // jsp_game.cpp: the main list is up (no submenu open)
extern "C" void (*g_cellpad_filter)(uint32_t port_no, uint16_t* buttons, uint16_t* lx, uint16_t* ly);   // toolkit patch 6501
extern "C" void (*g_cellpad_rstick_filter)(uint32_t port_no, uint16_t* rx, uint16_t* ry);
extern "C" int jsp_online_edit_begin(char* err, int n);    // jsp_online.cpp: the settings page's backend (as jsp_port_menu.cpp's)
extern "C" int jsp_online_edit_row(int field, char* out, int n);
extern "C" int jsp_online_edit_get(int field, char* out, int n);
extern "C" int jsp_online_edit_set(int field, const char* v, char* hint, int n);
extern "C" void jsp_online_edit_cycle(int field, int dir);
extern "C" int jsp_online_edit_save(char* msg, int n);
extern "C" int jsp_online_edit_method(void);
extern "C" void jsp_online_edit_set_method(int m);
extern "C" int jsp_online_edit_check(char* why, int n);
extern "C" int jsp_online_repsn_identity(char* server, int sn, char* name, int nn, char* comm, int cn, int* report_rtt);
extern "C" void jsp_setting_set_live(const char* key, const char* value);
namespace jps { std::string io_path(); bool io_load(std::string& text, std::string& note); bool io_save(const std::string& text, std::string& err); }
bool mp_on(); int mp_page_now(); bool mp_busy();            // feat_menu_pages.cpp (the two-page main menu)
// jsp_net_native.cpp: the hand-off scripts; jsp_discord.cpp: the join target; jsp_net_game.cpp (lane K, test14 1 vs 1): what this PC offers
extern "C" __attribute__((weak)) int jsp_native_nav_start(const char* script);
extern "C" __attribute__((weak)) int jsp_native_nav_busy(void);
extern "C" __attribute__((weak)) void jsp_native_nav_pad(uint16_t* b, uint16_t* lx, uint16_t* ly);
extern "C" __attribute__((weak)) void jsp_native_nav_blank(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly);   // FIX (test15 review 3): ports 1-3 during a drive
extern "C" __attribute__((weak)) int jsp_discord_join_room(uint64_t room);
extern "C" __attribute__((weak)) int jsp_online_1v1_room_mode(void);
extern "C" __attribute__((weak)) int jsp_native_1v1_on(void);              // jsp_net_native.cpp: JSP_ONLINE_1V1 not 0 (read at start)
extern "C" __attribute__((weak)) void jsp_port_menu_back_from_online(void);
extern "C" __attribute__((weak)) void jsp_port_menu_overlay_released(void);   // jsp_port_menu.cpp: draw the version line / notice again
extern "C" __attribute__((weak)) int jsp_native_nav_ready(void);               // jsp_net_native.cpp: the menu watch (icall hook) is in
extern "C" __attribute__((weak)) int jsp_discord_join_state(uint64_t* room);
extern "C" __attribute__((weak)) void jsp_discord_join_done(int ok);
extern "C" __attribute__((weak)) void jsp_net_overlay_released(void);        // jsp_net_game.cpp: draw its badge / ping / message line again
extern "C" __attribute__((weak)) const jpart::Art* jsp_net_pick_art(void);   // jsp_net_game.cpp: its after-match art (JSP_ROLLBACK_PICK=1)
extern "C" __attribute__((weak)) int jsp_discord_app_state(void);            // jsp_discord.cpp: the Discord row's application (1 set, 2 service, 0 none)
// FIX (test14 tester logs: Recent opponents stayed empty): what writes recent_opponents.txt after a finished rollback match
extern "C" __attribute__((weak)) int jsp_net_lobby_phase(void);             // jsp_net_game.cpp: 3 = a rollback match runs; any thread
extern "C" __attribute__((weak)) int jsp_net_ranked_rollback(void);        // jsp_net_game.cpp: 1 = Rank Match plays on rollback (read at install)
extern "C" __attribute__((weak)) int jsp_online_1v1_applied(void);          // jsp_net_game.cpp (lane K): the link plays 1 vs 1
extern "C" int ps3_np_matching2_room(uint64_t* room, int* members, int* max, int* is_owner, char* peer, int peer_n);   // toolkit patch 7924; any thread

namespace {

#define OLOG(...) do { std::fprintf(stderr, "[onlinemenu] " __VA_ARGS__); std::fflush(stderr); } while (0)

uint64_t now_ms() { return (uint64_t)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
std::string setting(const char* key)
{
    char b[300] = {};
    if (jsp_setting_get(key, b, (int)sizeof b) && b[0]) return b;
    const char* e = std::getenv(key);
    return e ? std::string(e) : std::string();
}

// The settings page's OS side: the same calls as jsp_port_menu.cpp's GameBackend / GameSettingsIO (the two pages are never open together).
struct Backend : jpm::Backend {
    static std::string call(int (*f)(int, char*, int), int field) { char b[300] = ""; f(field, b, sizeof b); return b; }
    bool begin(std::string& note) override { char b[300] = ""; const int r = jsp_online_edit_begin(b, sizeof b); note = b; return r == 0; }
    std::string row_text(int f) override { return call(jsp_online_edit_row, f); }
    std::string get_text(int f) override { return call(jsp_online_edit_get, f); }
    std::string set_text(int f, const std::string& v) override { char b[300] = ""; return jsp_online_edit_set(f, v.c_str(), b, sizeof b) ? b : ""; }
    void cycle(int f, int d) override { jsp_online_edit_cycle(f, d); }
    bool save(std::string& m) override { char b[300] = ""; const int r = jsp_online_edit_save(b, sizeof b); m = b; return r == 1; }
    const char* charset(int f) override { return f == jpm::ROW_SERVER ? "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-_:"
                                                                      : "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"; }
    size_t max_len(int f) override { return f == jpm::ROW_SERVER ? 260 : 16; }
    int method() override { return jsp_online_edit_method(); }
    void set_method(int m) override { jsp_online_edit_set_method(m); }
    std::string check() override { char b[300] = ""; return jsp_online_edit_check(b, sizeof b) ? b : ""; }
};
struct SettingsIO : jpm::SettingsIO {
    bool load(std::string& text, std::string& note) override { return jps::io_load(text, note); }
    bool save(const std::string& text, std::string& err) override { return jps::io_save(text, err); }
    const char* active(const char* key) override { return std::getenv(key); }
    void live(const char* key, const char* value) override { jsp_setting_set_live(key, value); }
    int poll_vk(bool) override { return 0; }
    std::string path() override { return jps::io_path(); }
};

// Everything the threads share lives in one object that is never destroyed: the detached worker and the art loader may still run while
// the process exits and the statics are torn down; they only ever touch this object (and the overlay calls).
struct Shared {
    std::mutex mu;                      // the flow, the view and the worker's inputs
    std::mutex ov_mu;                   // the overlay calls of this file (never taken with mu held: the pad thread never waits on a blit)
    std::condition_variable cv;
    jomb::Flow flow;
    jomb::Gate gate;                    // the pad thread's decisions (release, first frame, drive and list watch, the join target)
    jomb::PageView view; std::string view_key;
    bool work = false;                  // the worker has something to do
    uint64_t opened_at = 0;
    std::atomic<bool> view_open{ false };
    std::atomic<bool> open{ false };    // a page is open (the pad filter's lock-free test; set with g_flow.open under mu)
    std::atomic<bool> held{ false };    // this file holds the overlay layer
    std::atomic<bool> shown{ false };   // the page was published since it opened (input counts from then on)
    std::atomic<bool> art_ready{ false };
    std::atomic<bool> strip{ false };      // FIX (test15 review 1): a menu drive runs with no page open: the "Circle: Stop" band is wanted
    std::mutex recent_mu;                  // FIX (test15 review 7): one Recent save at a time (here: never destroyed while a save thread holds it)
    std::atomic<bool> hub_open{ false };   // FIX (test14): the hub (not the settings page alone from Port Settings) is open: Discord says "Online Battle menu"
    std::shared_ptr<const jponl::OnlineArt> oart; const jpart::Art* part = nullptr; jpui::Jmf jmf;   // set once by the loader (art_ready)
    std::atomic<const jpart::Art*> part_pub{ nullptr };   // the after-match art for jsp_net_game.cpp (shared, never freed)
    std::atomic<bool> exiting{ false }; // the host exit began (atexit): no more overlay calls, the filters pass reports through
    Backend be; SettingsIO io;          // the settings page's backend and file (here, not statics: nothing of this file is destroyed at exit)
    jomb::Snap base;                    // the parts of the Snap read once per open (server, recent, mode, version)
};
Shared& S = *new Shared;   // never freed (see above)
Backend& g_be = S.be;
SettingsIO& g_io = S.io;
jomb::Snap& g_base = S.base;
std::mutex& g_mu = S.mu;
jomb::Flow& g_flow = S.flow;
bool g_on = false;
bool g_edit = true;                   // JSP_PORT_MENU_EDIT=0: the settings stay read only
uint64_t g_idle_ms = jomb::kIdleLeaveMs;
uint16_t g_prev_raw = 0, g_stick = 0;
uint64_t g_snap_at = 0;
bool g_worker_started = false;
void (*g_prev_pad)(uint32_t, uint16_t*, uint16_t*, uint16_t*) = nullptr;
void (*g_prev_rstick)(uint32_t, uint16_t*, uint16_t*) = nullptr;

// ---- the art (loaded once, at registration, below normal) ---------------------------------------------------------------------------
void below_normal() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }
std::string exe_dir()
{
    char exe[1024] = "";
    const DWORD n = GetModuleFileNameA(nullptr, exe, sizeof exe);
    std::string d(exe, n < sizeof exe ? n : 0);
    const size_t sl = d.find_last_of("\\/");
    return sl == std::string::npos ? std::string(".") : d.substr(0, sl);
}
void load_art()
{
    below_normal();
    const uint64_t t0 = now_ms();
    // the disc copy's data folder: ppu_vfs_root is the folder holding PS3_GAME (main.cpp: from the EBOOT path the launcher starts, or
    // PS3_VFS_ROOT), the same folder the game itself reads; the after-match menu reads its art the same way (jsp_net_game.cpp pk_art_start)
    std::string dir = ppu_vfs_root && *ppu_vfs_root ? ppu_vfs_root : ".";
    while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
    dir += "/PS3_GAME/USRDIR/data/PS3";
    std::vector<std::string> log;
    std::shared_ptr<const jponl::OnlineArt> oart;
    const jpart::Art* part = nullptr;
    try {
        jpart::DirIo io(dir);
        oart = std::make_shared<const jponl::OnlineArt>(jponl::load_online_art(io, log));
        // the after-match art: jsp_net_game.cpp's copy when it has one (JSP_ROLLBACK_PICK=1), else ours, which it then uses too
        part = jsp_net_pick_art ? jsp_net_pick_art() : nullptr;
        if (part) log.push_back("after-match art shared with the post-game menu");
        else part = new jpart::Art(jpart::load_art(io, log));   // kept for the process
    } catch (...) { log.push_back("art not read (error); flat shapes"); }
    for (const std::string& l : log) OLOG("%s\n", l.c_str());
    jpui::Jmf jmf; std::string why;
    const std::string ld = setting("JSP_MENU_LABEL_DIR");
    bool ok = false;
    for (const std::string& d : { ld, exe_dir(), std::string(".") }) if (!d.empty() && jpui::jmf_load(d + "/menu_font.jmf", jmf, &why)) { ok = true; break; }
    OLOG("art ready in %llu ms from %s: online pieces %d of %d, after-match art %s, menu font %s\n", (unsigned long long)(now_ms() - t0), dir.c_str(),
         oart ? oart->count() : 0, int(jponl::N_PIECES), part ? part->summary().c_str() : "none", ok ? "yes" : ("no (" + why + ")").c_str());
    {
        std::lock_guard<std::mutex> lk(g_mu);
        S.oart = oart; S.part = part; S.jmf = std::move(jmf); S.part_pub.store(part, std::memory_order_release);
        S.art_ready = true;
        S.work = true; S.cv.notify_one();
    }
}

// ---- the worker: backdrop, paint, publish --------------------------------------------------------------------------------------------
void publish(int cw, int ch, const std::vector<uint8_t>& pic, const jomb::Rect& br, const std::vector<uint8_t>& busy, bool real)
{
    std::lock_guard<std::mutex> lk(S.ov_mu);
    if (!S.view_open || S.exiting) return;   // closed meanwhile (never draw over what replaced the page), or the process is ending
    S.held = true;
    if (!jsp_overlay_begin(cw, ch)) return;
    if (!pic.empty()) jsp_overlay_blit_rgba(0, 0, cw, ch, pic.data(), cw * 4);
    if (br.w > 0 && busy.size() == size_t(br.w) * br.h * 4) jsp_overlay_blit_rgba(br.x, br.y, br.w, br.h, busy.data(), br.w * 4);
    jsp_overlay_end();
    if (real) S.shown = true;
}
// FIX (test15 review 1): while a menu drive runs (the page closed for it), a band at the bottom of the screen says so and that Circle stops it,
// for as long as it runs (it was only in the hub's 1.2 s notice before the drive). The game's colours, as the main menu's notice band.
void draw_strip()
{
    std::lock_guard<std::mutex> lk(S.ov_mu);
    if (S.exiting || S.view_open) return;
    S.held = true;
    if (!jsp_overlay_begin(1280, 720)) return;
    const char* t1 = jomb::kDriveStripText;
    const char* t2 = jomb::kDriveStripStop;
    const float sc = 0.75f, w2 = jsp_overlay_text_width(t2, sc);
    jsp_overlay_fill_rect(0, 640, 1280, 56, JSP_RGBA(16, 20, 40, 225));
    jsp_overlay_fill_rect(0, 636, 1280, 4, JSP_RGBA(240, 190, 30, 255));
    jsp_overlay_text_style(40, 654, t1, sc, JSP_RGBA(255, 255, 255, 255), 0);
    jsp_overlay_text_style(1240 - (w2 > 0 ? w2 : 180), 654, t2, sc, JSP_RGBA(255, 214, 72, 255), 0);
    jsp_overlay_end();
}
void worker()
{
    below_normal();
    jpui::BackdropCache bd;
    bd.set_worker_setup(below_normal);
    jomb::PaintCache pc;
    std::vector<uint8_t> pic, busy_pic;
    jpui::Canvas c;   // the page canvas, kept between repaints (make() reuses its memory); freed with the picture when the page closes
    std::string painted_key; bool painted_page = false, loading_shown = false;
    int cw = 0, ch = 0, phase = 0;
    jomb::Rect br;
    uint64_t last_step = 0;
    bool strip_drawn = false;
    for (;;) {
        jomb::PageView v; bool open;
        {
            std::unique_lock<std::mutex> lk(g_mu);
            if (S.view_open || S.held || S.strip) S.cv.wait_for(lk, std::chrono::milliseconds(60), [] { return S.work; });   // open: the spinner, the backdrop
            else S.cv.wait(lk, [] { return S.work; });   // closed: asleep until a page opens (or the art arrives)
            if (S.exiting) { S.cv.wait(lk, [] { return false; }); }   // the process is ending: asleep for good, no overlay call from here
            S.work = false;
            open = S.view_open;
            if (open) v = S.view;
        }
        if (!open && S.strip.load()) {   // FIX (test15 review 1): the drive's band (drawn once; a page that opens draws over the whole layer)
            if (!strip_drawn) { draw_strip(); strip_drawn = true; OLOG("menu drive: the \"Circle: Stop\" band is up\n"); }
            continue;
        }
        strip_drawn = false;
        if (!open) {
            if (S.held.load()) {
                { std::lock_guard<std::mutex> lk(S.ov_mu); if (!S.exiting) jsp_overlay_close(); S.held = false; }
                pc.clear(); painted_key.clear(); loading_shown = false; bd.close();
                std::vector<uint8_t>().swap(pic); std::vector<uint8_t>().swap(busy_pic); c = jpui::Canvas();   // the 8 MB picture and the canvas
                OLOG("page closed, overlay released\n");
                if (jsp_port_menu_overlay_released) jsp_port_menu_overlay_released();   // its version line and top-menu notice come back
                if (jsp_net_overlay_released) jsp_net_overlay_released();               // the badge, ping or message line it had up
            }
            painted_key.clear(); loading_shown = false;
            continue;
        }
        int ow = 0, oh = 0;
        jsp_overlay_output_size(&ow, &oh);
        if (ow <= 0 || oh <= 0) { ow = 1280; oh = 720; }
        if (oh > 1080) { ow = int((int64_t)ow * 1080 / oh); oh = 1080; }   // composed at most 1080 lines high; the overlay stretches it
        if (ow != cw || oh != ch) { cw = ow; ch = oh; painted_key.clear(); pc.clear(); loading_shown = false; }
        if (!S.art_ready) {   // the first open before the disc art is in: a dark page and the spinner at once, the page itself when it is ready
            const int bs = std::max(32, ch / 8);
            const jomb::Rect lr{ (cw - bs) / 2, (ch - bs) / 2, bs, bs };
            bool step = now_ms() - last_step >= 125;
            if (!loading_shown || step) {
                last_step = now_ms(); phase = (phase + 1) % 8;
                if (!loading_shown || pic.size() != size_t(cw) * ch * 4) { pic.assign(size_t(cw) * ch * 4, 0); for (size_t i = 3; i < pic.size(); i += 4) { pic[i - 3] = 14; pic[i - 2] = 14; pic[i - 1] = 18; pic[i] = 255; } }
                jpui::Canvas bc; bc.make(lr.w, lr.h);
                jomb::paint_busy(bc, phase, nullptr);
                jpui::Canvas full; full.make(lr.w, lr.h);
                for (size_t i = 0; i < full.c.size(); i += 4) { full.c[i] = 14 / 255.0f; full.c[i + 1] = 14 / 255.0f; full.c[i + 2] = 18 / 255.0f; full.c[i + 3] = 1; }
                jpui::blit(full, bc, 0, 0);
                full.straight(busy_pic);
                publish(cw, ch, pic, lr, busy_pic, false);   // a begin clears the layer: the whole frame every time
                loading_shown = true;
            }
            continue;
        }
        v.w = cw; v.h = ch;
        jpui::BackdropOpts o; o.w = cw; o.h = ch;
        bd.start(S.oart, o);
        bd.poll();
        const std::shared_ptr<const jpui::BackdropPage> page = bd.page();
        const std::string line = bd.log_once();
        if (!line.empty()) OLOG("%s\n", line.c_str());
        const std::string key = v.key();
        bool publish_now = false;
        if (key != painted_key || (page && !painted_page)) {
            const uint64_t t0 = now_ms();
            c.make(cw, ch);
            jomb::Res r; r.online = S.oart.get(); r.art = S.part; r.jmf = S.jmf.ok() ? &S.jmf : nullptr; r.page = page.get();
            try {
                jomb::Painter P(c, r, pc);
                P.paint(v);
                c.straight(pic);
            } catch (...) { OLOG("paint failed; page kept as it was\n"); continue; }
            painted_key = key; painted_page = page != nullptr; br = jomb::busy_rect(v, cw, ch);
            const uint64_t ms = now_ms() - t0;
            if (ms > 120) OLOG("paint %dx%d took %llu ms\n", cw, ch, (unsigned long long)ms);
            publish_now = true;
        }
        if (br.w > 0 && now_ms() - last_step >= 125) {   // the busy icon: the only motion
            last_step = now_ms(); phase = (phase + 1) % 8;
            jpui::Canvas bc; bc.make(br.w, br.h);
            jomb::paint_busy(bc, phase, S.part);
            bc.straight(busy_pic);
            publish_now = true;
        }
        if (publish_now) publish(cw, ch, pic, br, busy_pic, true);
    }
}
void kick() { S.work = true; S.cv.notify_one(); }   // g_mu held
void start_worker()
{
    if (g_worker_started) return;
    g_worker_started = true;
    try { std::thread(load_art).detach(); std::thread(worker).detach(); } catch (...) { OLOG("no worker thread: the pages cannot be drawn\n"); }
}

// ---- data -------------------------------------------------------------------------------------------------------------------------
// this game's version as the main menu's version line reads it: JSP_PORT_VERSION, then release.txt beside the exe or in its parent folder;
// "" for a local build (jsp_port_menu.cpp load_version_line, jsp_net_game.cpp own_release)
std::string own_release()
{
    const std::string e = setting("JSP_PORT_VERSION");
    if (!e.empty() && jpv::valid_version(e)) return e;
    std::string dir = exe_dir();
    for (int i = 0; i < 2 && !dir.empty(); i++) {
        std::string t;
        if (FILE* f = std::fopen((dir + "\\release.txt").c_str(), "rb")) { char b[256]; t.assign(b, std::fread(b, 1, sizeof b, f)); std::fclose(f); }
        const std::string v = jpv::parse_version_txt(t);
        if (!v.empty()) return v;
        const size_t sl = dir.find_last_of("\\/");
        if (sl == std::string::npos) break;
        dir.resize(sl);
    }
    return "";
}
// the Recent opponents file: beside play_settings.txt
std::string recent_path()
{
    std::string p = jps::io_path();
    const size_t sl = p.find_last_of("\\/");
    return (sl == std::string::npos ? std::string(".") : p.substr(0, sl)) + "/" + jorc::kFileName;
}
// FIX (test14 tester logs: nothing ever wrote recent_opponents.txt): port 0's pad thread, every report. While a rollback match runs, the room view
// once a second (the other member's online name); when a match of at least 30 s ends, the opponent goes into the file (opt-in, JSP_ONLINE_RECENT=1),
// on a thread of its own (a load, an add, a flushed save: never on the pad thread).
jorc::MatchWatch g_match;
uint64_t g_match_peek = 0;
void recent_tick(uint64_t now)
{
    if (!jsp_net_lobby_phase || S.exiting.load()) return;   // FIX (test15 review 7): no save once the process is ending
    const bool running = jsp_net_lobby_phase() == jorc::MatchWatch::kRunning;
    if (!running && !g_match.running()) return;   // the common case: one atomic read
    std::string peer; uint64_t room = 0; jor::Mode mode = jor::Mode::Unknown;
    if (running) {
        if (now - g_match_peek < 1000) return;
        g_match_peek = now;
        char pn[20] = ""; int members = 0, max = 0, own = 0;
        if (ps3_np_matching2_room(&room, &members, &max, &own, pn, (int)sizeof pn) != 2) { room = 0; pn[0] = 0; }
        peer = pn;
        mode = jsp_online_1v1_applied && jsp_online_1v1_applied() ? jor::Mode::M1v1 : jor::Mode::M2v2;
    }
    const jorc::Record r = g_match.tick(running, now, peer, room, mode);
    if (!r.due || !jorc::enabled(setting(jorc::kKeyRecent).c_str())) return;
    char srv[160] = "", nm[64] = "", cid[24] = ""; int rtt = 0;
    if (!jsp_online_repsn_identity(srv, sizeof srv, nm, sizeof nm, cid, sizeof cid, &rtt) || !srv[0]) { OLOG("recent: no online server: the opponent is not kept\n"); return; }
    const std::string server = srv, self = nm, path = recent_path();
    const int cap = jorc::cap_of(setting(jorc::kKeyRecentMax).c_str());
    try {
        std::thread([r, server, self, path, cap] {
            if (S.exiting.load()) return;   // FIX (test15 review 7): the game is exiting: the old file stays as it was
            std::lock_guard<std::mutex> lk(S.recent_mu);
            if (S.exiting.load()) return;
            const bool ok = jorc::record_opponent(path, cap, r, server, self, (int64_t)std::time(nullptr));
            OLOG("recent: the opponent of the match that ended %s (%s)\n", ok ? "kept" : "NOT kept", jor::mode_text(r.mode));   // no name in the log
        }).detach();
    } catch (...) { OLOG("recent: no thread: the opponent is not kept\n"); }
}
void read_base()
{
    jomb::Snap s;
    char srv[160] = "", nm[64] = "", cid[24] = ""; int rtt = 0;
    if (jsp_online_repsn_identity(srv, sizeof srv, nm, sizeof nm, cid, sizeof cid, &rtt)) s.server = srv;
    s.offer_mode = jsp_online_1v1_room_mode ? jsp_online_1v1_room_mode() : (setting("JSP_ONLINE_MODE") == "1v1" || setting("JSP_ONLINE_MODE") == "1" ? 1 : 2);
    s.one_ok = jsp1::switch_on(setting(jsp1::kSwitchKey).c_str()) && (!jsp_native_1v1_on || jsp_native_1v1_on());
    s.rollback = jpno::flag_on(std::getenv(jpno::kKeyOn));
    s.ranked_rb = s.rollback && jsp_net_ranked_rollback && jsp_net_ranked_rollback();   // ENHANCEMENT (test15): the Rank Match tile
    s.discord_app = jsp_discord_app_state ? jsp_discord_app_state() : 1;   // FIX (test14 logs): the Discord row as the presence sees it
    s.release = own_release();   // FIX (text review): the version the main menu shows; it was only JSP_PORT_VERSION, empty in the real game
    s.version = s.release.empty() ? std::string("J-Stars Victory VS+") : "J-Stars Victory VS+  " + s.release;
    s.recent_on = jorc::enabled(setting("JSP_ONLINE_RECENT").c_str());
    if (s.recent_on) {   // the local file beside play_settings.txt (opt-in), read once per open
        jorc::RecentStore st;
        st.load_file(recent_path());
        const int64_t now_s = (int64_t)std::time(nullptr);
        for (const jorc::Opponent& o : s.server.empty() ? st.list() : st.on_server(s.server))
            s.recent.push_back({ o.name, jor::mode_text(o.mode), jorc::when_text(o.when, now_s) });
    }
    g_base = s;
}
jomb::Snap snap_now(uint64_t now, bool force)
{
    jomb::Snap s = g_base;
    s.now = now;
    s.list_on = jrd::list_enabled();
    if (s.list_on) jrd::poll(now, force);
    s.list = jrd::list();
    s.rtt = jrd::my_rtt_ms();
    return s;
}

// ---- open / close (g_mu held) ----------------------------------------------------------------------------------------------------
void open_common(uint64_t now, bool hub)
{
    g_flow.be = g_edit ? &g_be : nullptr; g_flow.io = g_edit ? &g_io : nullptr; g_flow.idle_ms = g_idle_ms;
    S.shown = false; S.opened_at = now;
    S.gate.opened(now, hub, jsp_native_nav_busy && jsp_native_nav_busy());
}
void publish_view()
{
    S.open = g_flow.open;
    S.hub_open = g_flow.open && !g_flow.from_port_menu;
    S.view = g_flow.view(0, 0); S.view_key = S.view.key(); S.view_open = true;
    start_worker(); kick();
    for (auto& e : g_flow.events) OLOG("%s\n", e.c_str());
    g_flow.events.clear();
}
void close_locked(const char* why)
{
    if (g_flow.open) g_flow.close(why);
    S.open = false; S.hub_open = false;
    if (S.view_open) S.gate.closed();   // every button held now stays hidden until it is let go
    S.view_open = false; kick();
    for (auto& e : g_flow.events) OLOG("%s\n", e.c_str());
    g_flow.events.clear();
}
void close_page(const char* why) { std::lock_guard<std::mutex> lk(g_mu); close_locked(why); }

// ---- actions (outside g_mu: they call into other files) ---------------------------------------------------------------------------
void give_up_join(const char* why)
{
    const uint64_t room = S.gate.join_room();   // the gate is the pad thread's: no lock
    S.gate.join_set(0);
    if (room && jsp_discord_join_done) { jsp_discord_join_done(0); OLOG("join target of room %llu given up: %s\n", (unsigned long long)room, why); }
}
// FIX (text review item 1; test14 tester logs: every hand-off was stopped by a press): before the hub closes for a hand-off it says for
// kNoticeMs that the game's menus are opened for the player. Pad thread only. Circle meanwhile cancels it; other input is ignored.
constexpr uint64_t kNoticeMs = 1200;
struct Notice { bool on = false; jomb::Action a; uint64_t at = 0; uint16_t prev = 0xFFFF; int mode_saved = 0; };   // mode_saved: release review L6
Notice g_notice;
void notice_start(const jomb::Action& a)
{
    // FIX (test15 review 9): a Recent row's "tell NAME" hint is the notice itself (it was replaced at once), and stays a little longer
    g_notice.on = true; g_notice.a = a; g_notice.mode_saved = 0; g_notice.at = now_ms() + (a.hint.empty() ? kNoticeMs : jomb::kHintNoticeMs); g_notice.prev = 0xFFFF;
    std::lock_guard<std::mutex> lk(g_mu);
    g_flow.notice(jomb::handoff_notice(a));
}
// the notice was dropped (Circle, or the page closed for another reason): the join target of a Join goes too
void notice_cancel(const char* why)
{
    if (!g_notice.on) return;
    g_notice.on = false;
    OLOG("hand-off %s cancelled: %s\n", jomb::go_text(g_notice.a.go), why);
    if (g_notice.a.go == jomb::Go::JoinRoom) give_up_join(why);
}
void run(const jomb::Action& a)
{
    using jomb::Go;
    switch (a.go) {
    case Go::Leave: close_page("leave"); break;
    case Go::BackToPortMenu:
        close_page("back to Port Settings");
        for (int i = 0; i < 250 && S.held.load(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));   // the worker lets the layer go first
        if (jsp_port_menu_back_from_online) jsp_port_menu_back_from_online();
        break;
    case Go::Refresh: case Go::Test: jrd::poll(now_ms(), true); break;
    case Go::JoinRoom:
        if (!jsp_discord_join_room || !jsp_discord_join_room(a.room)) {
            OLOG("join room %llu: the join target is not available in this build: the game's own Search for a Room instead\n", (unsigned long long)a.room);
            close_page("hand-off");
            if (jsp_native_nav_start) jsp_native_nav_start(jomb::nav_script(Go::Search));
            break;
        }
        S.gate.join_set(a.room);
        [[fallthrough]];
    case Go::Ranked: case Go::Create: case Go::Search: {
        int saved = 0;   // FIX (test15 release review L6): the room mode this Create saved (a Circle on the notice says so)
        if (a.go == Go::Create && a.mode) {   // the host's 1 VS 1 / 2 VS 2 chip, saved as the Settings page saves it, before the game's Create a Room
            std::string err;
            const char* mt = a.mode == 1 ? "1v1" : "2v2";
            if (!g_edit) OLOG("create: room mode %s not saved (read only: JSP_PORT_MENU_EDIT=0)\n", mt);
            else if (jomb::write_room_mode(g_io, a.mode, err)) { OLOG("create: room mode %s saved\n", mt); saved = a.mode == 1 ? 1 : 2; }
            else OLOG("create: room mode %s NOT saved: %s\n", mt, err.c_str());
        }
        // FIX (text review / test14 tester logs): first a short notice on the page that the game's menus will be driven, then the drive
        notice_start(a);
        g_notice.mode_saved = saved;
        break;
    }
    default: break;
    }
}
void finish_handoff(const jomb::Action& a)
{
    close_page("hand-off");
    const char* sc = jomb::nav_script(a.go);
    const int ok = sc && jsp_native_nav_start ? jsp_native_nav_start(sc) : 0;
    OLOG("hand-off %s: %s (%s)\n", jomb::go_text(a.go), ok ? sc : "the menus are not driven (no autopilot in this build, one is running, or the menu watch is off): pick it by hand", a.why.c_str());
    if (a.go == jomb::Go::JoinRoom) {
        if (ok) S.gate.join_driving();
        else give_up_join("the hand-off did not start");   // never leave the game's own search pointed at one room
    }
}

// ---- the pads ---------------------------------------------------------------------------------------------------------------------
int menu_row()
{
    const uint32_t m = jsp_main_menu_obj();
    if (m < 0x10000u || m >= 0x30000000u || vm_read32(m) != 0x0087D600u) return -1;
    return (int)vm_read32(m + 0x44);
}
void pad_closed(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly, uint64_t now)
{
    S.gate.release(port, b, lx, ly);   // the buttons held when a page closed stay hidden from everything after this filter until let go
    if (port != 0) { if (jsp_native_nav_blank) jsp_native_nav_blank(port, b, lx, ly); return; }   // FIX (test15 review 3): ports 1-3 during a drive
    recent_tick(now);   // FIX (test14): Recent opponents (no page is open during a match)
    const uint16_t own = *b;   // the player's own buttons (after the release mask), before a hand-off script adds its presses
    if (jsp_native_nav_pad) jsp_native_nav_pad(b, lx, ly);   // a hand-off script, when jsp_net_native.cpp's own filter is not installed
    {   // FIX (test15 review 1): the "Circle: Stop" band for as long as a drive runs
        const bool drv = jsp_native_nav_busy && jsp_native_nav_busy();
        if (drv != S.strip.load()) { std::lock_guard<std::mutex> lk(g_mu); S.strip = drv; kick(); OLOG("menu drive %s\n", drv ? "runs: the band says Circle stops it" : "ended"); }
    }
    {   // the join target of a hand-off: given up when its drive ended without joining (player input, the 60 s limit, a stall)
        if (S.gate.join_room()) {
            const bool busy = jsp_native_nav_busy && jsp_native_nav_busy();
            uint64_t room = 0;
            const int st = jsp_discord_join_state ? jsp_discord_join_state(&room) : 0;
            const bool drop = S.gate.join_tick(busy, st, room);
            if (drop && jsp_discord_join_done) { jsp_discord_join_done(0); OLOG("join target of room %llu given up: the hand-off ended without joining\n", (unsigned long long)room); }
        }
    }
    const uint16_t raw = own, edge = (uint16_t)(raw & ~g_prev_raw);   // the player's press opens the hub, never a scripted one
    g_prev_raw = raw;
    if (!g_on || !(edge & jomb::B_CROSS)) return;
    const bool page_ok = mp_on() ? (mp_page_now() == 1 && !mp_busy()) : true;
    const bool nav = jsp_native_nav_busy && jsp_native_nav_busy();
    if (!jomb::open_hub_now(true, jsp_main_list_open() != 0, page_ok, menu_row(), true, nav)) return;
    *b = (uint16_t)(*b & ~jomb::B_CROSS);   // the game never sees this press: its Online Battle list does not open
    read_base();
    std::lock_guard<std::mutex> lk(g_mu);
    open_common(now, true);
    g_flow.open_hub(now);
    g_flow.update(snap_now(now, true)); g_snap_at = now;
    publish_view();
}
void pad(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (S.exiting.load(std::memory_order_acquire)) { if (g_prev_pad) g_prev_pad(port, b, lx, ly); return; }   // the process is ending
    const uint64_t now = now_ms();
    if (!S.open.load(std::memory_order_acquire)) {   // no page: no lock
        if (port == 0 && g_notice.on) notice_cancel("the page closed");
        pad_closed(port, b, lx, ly, now);
        if (g_prev_pad) g_prev_pad(port, b, lx, ly);
        return;
    }
    // open: every port reads an empty report; port 0 drives the page
    const uint16_t raw = *b;
    const uint8_t sx = (uint8_t)*lx, sy = (uint8_t)*ly;
    *b = 0; *lx = 0x80; *ly = 0x80;
    if (port == 0) {
        const bool nav = jsp_native_nav_busy && jsp_native_nav_busy();
        const bool list = jsp_main_list_open() != 0;
        g_stick = jomb::stick_buttons(sx, sy, g_stick);
        if (g_notice.on) {   // FIX (text review): the hand-off notice is up: Circle cancels, the time runs out into the drive, nothing else counts
            const uint16_t edge = uint16_t(raw & ~g_notice.prev);
            g_notice.prev = raw;
            if (edge & jomb::B_CIRCLE) {
                notice_cancel("Circle on the notice");
                std::lock_guard<std::mutex> lk(g_mu);
                g_flow.notice(jomb::stopped_text(g_notice.mode_saved));
                g_flow.prev = 0xFFFF;   // the Circle that cancelled is no Back on the page
            } else if (now >= g_notice.at) {
                g_notice.on = false;
                finish_handoff(g_notice.a);
            } else if (!list) {
                notice_cancel("the main menu went away under the hub");
            }
            if (g_notice.on || S.open.load()) {   // the notice (or the stopped line) on the page
                std::lock_guard<std::mutex> lk(g_mu);
                if (g_flow.open) {
                    jomb::PageView v = g_flow.view(0, 0);
                    std::string k = v.key();
                    if (k != S.view_key) { S.view = std::move(v); S.view_key = std::move(k); kick(); }
                }
            }
            if (g_prev_pad) g_prev_pad(port, b, lx, ly);
            return;
        }
        std::vector<jomb::Action> acts;
        {
            std::lock_guard<std::mutex> lk(g_mu);
            const jomb::Gate::Open o = S.gate.open_tick(now, S.shown.load(), nav, list, raw);
            if (o == jomb::Gate::CLOSE_DRIVE || o == jomb::Gate::CLOSE_LIST || o == jomb::Gate::CLOSE_USER) {
                close_locked(o == jomb::Gate::CLOSE_DRIVE ? "a menu drive started (a Discord Join?): the game's own screens take over"
                             : o == jomb::Gate::CLOSE_LIST ? "the main menu went away under the hub" : "Circle before the page was on screen");
            } else {
                // DROP: the page is not on screen yet (the first open loads the disc art): input does nothing until it is
                if (o == jomb::Gate::FEED) g_flow.feed((uint16_t)(raw | g_stick), now);
                if (now - g_snap_at >= 100 || !g_flow.out.empty()) { g_flow.update(snap_now(now, false)); g_snap_at = now; }
                acts = g_flow.take();
                for (auto& e : g_flow.events) OLOG("%s\n", e.c_str());
                g_flow.events.clear();
                if (g_flow.open) {
                    jomb::PageView v = g_flow.view(0, 0);
                    std::string k = v.key();
                    if (k != S.view_key) { S.view = std::move(v); S.view_key = std::move(k); kick(); }
                }
            }
        }
        for (const jomb::Action& a : acts) run(a);
    }
    if (g_prev_pad) g_prev_pad(port, b, lx, ly);
}
void rstick(uint32_t port, uint16_t* rx, uint16_t* ry)
{
    if (g_prev_rstick) g_prev_rstick(port, rx, ry);
    if (!S.exiting.load(std::memory_order_acquire) && S.open.load(std::memory_order_acquire)) { *rx = 0x80; *ry = 0x80; }
}

}  // namespace

// The overlay layer is shared: jsp_port_menu.cpp and jsp_net_game.cpp draw nothing while this file holds it.
extern "C" int jsp_online_menu_overlay_held(void) { return !S.exiting.load() && (S.held.load() || S.view_open.load()) ? 1 : 0; }
extern "C" int jsp_online_menu_b_on(void) { return g_on ? 1 : 0; }
// FIX (test14 tester logs: the open hub showed as "Main menu" on Discord): 1 = the hub is open (jsp_discord.cpp: "Online Battle menu"). Any thread.
extern "C" int jsp_online_menu_hub_open(void) { return g_on && !S.exiting.load() && S.hub_open.load() ? 1 : 0; }
// A pad filter installed after this file's (so it runs first: JSP_ROLLBACK_PICK's) calls this at its top: the buttons held when a page
// closed are hidden from it too. With no page ever closed it changes nothing. Pad thread only, no lock.
extern "C" void jsp_online_menu_pad_first(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (!g_on || S.exiting.load(std::memory_order_acquire) || S.open.load(std::memory_order_acquire)) return;
    S.gate.release_first(port, b, lx, ly);
}
// The after-match art this file loaded (null until loaded, or with the switch off): jsp_net_game.cpp uses it instead of a second copy.
extern "C" const jpart::Art* jsp_online_menu_after_art(void) { return S.part_pub.load(std::memory_order_acquire); }
// Port Settings > Online with the switch on: the new Online Settings page alone (1 = taken; the Port Settings page closes itself).
// Called by jsp_port_menu.cpp's pad filter with its own lock held; this takes g_mu after it (never the other way round).
extern "C" int jsp_online_menu_settings_take(void)
{
    if (!g_on) return 0;
    if (S.open.load()) return 0;
    std::lock_guard<std::mutex> lk(g_mu);
    const uint64_t now = now_ms();
    open_common(now, false);
    g_base.discord_app = g_flow.snap.discord_app = jsp_discord_app_state ? jsp_discord_app_state() : 1;   // FIX (test14 logs): no read_base on this path
    g_flow.open_settings_only(now);
    publish_view();
    return 1;
}

// stubs.cpp, after every other pad filter is set (this one runs first and sees the player's raw report).
extern "C" void jsp_register_online_menu(void)
{
    const std::string v = setting("JSP_ONLINE_MENU_B");
    if (!jomb::menu_b_on(v.empty() ? nullptr : v.c_str())) return;   // the default: nothing installs
    if (!jsp_game_is_us()) { OLOG("JSP_ONLINE_MENU_B=1: the new online menus are " JSP_NOT_THIS_DISC "\n"); return; }
    if (!std::getenv("PS3_NET_ONLINE")) { OLOG("JSP_ONLINE_MENU_B=1, but the game's own online is off (no online server set): the menus stay off\n"); return; }
    const std::string idle = setting("JSP_ONLINE_MENU_IDLE_S");
    if (!idle.empty()) { const long s = std::strtol(idle.c_str(), nullptr, 10); g_idle_ms = s <= 0 ? 0 : (uint64_t)s * 1000; }
    g_edit = jomb::settings_editable(std::getenv("JSP_PORT_MENU_EDIT"));
    g_on = true;
    std::atexit([] { S.exiting = true; });   // the host's exit(): after this the worker makes no overlay call and the filters pass through
    g_prev_pad = g_cellpad_filter; g_cellpad_filter = pad;
    g_prev_rstick = g_cellpad_rstick_filter; g_cellpad_rstick_filter = rstick;
    {   // the art now, below normal, so the first open shows the page at once (a dark page with the spinner meanwhile)
        std::lock_guard<std::mutex> lk(g_mu);
        start_worker();
    }
    const int watch = jsp_native_nav_ready ? jsp_native_nav_ready() : 0;
    OLOG("on (JSP_ONLINE_MENU_B=1): Online Battle opens the layout B hub, Port Settings > Online the new settings page%s; idle leave %llu s; hand-offs %s, join target %s\n",
         g_edit ? "" : " (read only: JSP_PORT_MENU_EDIT=0)", (unsigned long long)(g_idle_ms / 1000),
         !jsp_native_nav_start ? "MISSING" : watch ? "on" : "OFF (the menu watch is not installed: pick by hand)", jsp_discord_join_room ? "on" : "MISSING");
}
