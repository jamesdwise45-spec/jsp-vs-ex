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
// Threads: the pad filter (the game's thread that reads the pads) feeds the flow and builds the view under g_mu; ONE worker thread (below
// normal priority) loads the art once (the game's online art and after-match art from the disc copy, menu_font.jmf), owns the
// BackdropCache, paints the view and publishes it (jsp_overlay_begin ... end: one blit). Nothing is painted on the render thread.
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
#include "jsp_online_roomdata.h"
#include "jsp_online_recent.h"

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
extern "C" __attribute__((weak)) int jsp_discord_join_room(uint64_t room);
extern "C" __attribute__((weak)) int jsp_online_1v1_room_mode(void);
extern "C" __attribute__((weak)) void jsp_port_menu_back_from_online(void);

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
Backend g_be;
SettingsIO g_io;

std::mutex g_mu;                      // the flow, the view and the worker's inputs
jomb::Flow g_flow;
bool g_on = false;
uint64_t g_idle_ms = jomb::kIdleLeaveMs;
uint16_t g_prev_raw = 0, g_stick = 0;
uint64_t g_snap_at = 0;
jomb::Snap g_base;                    // the parts of the Snap read once per open (server, recent, mode, version)
std::condition_variable g_cv;
bool g_work = false;                  // the worker has something to do
jomb::PageView g_view; std::atomic<bool> g_view_open{ false }; std::string g_view_key;
std::atomic<bool> g_held{ false };    // this file holds the overlay layer
bool g_worker_started = false;
void (*g_prev_pad)(uint32_t, uint16_t*, uint16_t*, uint16_t*) = nullptr;
void (*g_prev_rstick)(uint32_t, uint16_t*, uint16_t*) = nullptr;

// ---- the worker: art, backdrop, paint, publish ---------------------------------------------------------------------------------------
void below_normal() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL); }
std::string exe_dir()
{
    char exe[1024] = "";
    const DWORD n = GetModuleFileNameA(nullptr, exe, sizeof exe);
    std::string d(exe, n < sizeof exe ? n : 0);
    const size_t sl = d.find_last_of("\\/");
    return sl == std::string::npos ? std::string(".") : d.substr(0, sl);
}
void worker()
{
    below_normal();
    std::shared_ptr<const jponl::OnlineArt> oart;
    const jpart::Art* part = nullptr;
    jpui::Jmf jmf;
    {   // the art, once: decoded into memory only (nothing is written)
        const uint64_t t0 = now_ms();
        std::string dir = ppu_vfs_root && *ppu_vfs_root ? ppu_vfs_root : ".";
        while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
        dir += "/PS3_GAME/USRDIR/data/PS3";
        std::vector<std::string> log;
        try {
            jpart::DirIo io(dir);
            oart = std::make_shared<const jponl::OnlineArt>(jponl::load_online_art(io, log));
            part = new jpart::Art(jpart::load_art(io, log));   // kept for the process
        } catch (...) { log.push_back("art not read (error); flat shapes"); }
        for (const std::string& l : log) OLOG("%s\n", l.c_str());
        std::string why;
        const std::string ld = setting("JSP_MENU_LABEL_DIR");
        bool ok = false;
        for (const std::string& d : { ld, exe_dir(), std::string(".") }) if (!d.empty() && jpui::jmf_load(d + "/menu_font.jmf", jmf, &why)) { ok = true; break; }
        OLOG("art ready in %llu ms: online pieces %d, after-match art %s, menu font %s\n", (unsigned long long)(now_ms() - t0), oart ? oart->count() : 0,
             part ? part->summary().c_str() : "none", ok ? "yes" : ("no (" + why + ")").c_str());
    }
    jpui::BackdropCache bd;
    bd.set_worker_setup(below_normal);
    jomb::PaintCache pc;
    std::vector<uint8_t> pic, busy_pic;
    std::string painted_key; bool painted_page = false;
    int cw = 0, ch = 0, phase = 0;
    jomb::Rect br;
    uint64_t last_step = 0;
    for (;;) {
        jomb::PageView v; bool open;
        {
            std::unique_lock<std::mutex> lk(g_mu);
            g_cv.wait_for(lk, std::chrono::milliseconds(60), [] { return g_work; });
            g_work = false;
            open = g_view_open;
            if (open) v = g_view;
        }
        if (!open) {
            if (g_held.load()) { jsp_overlay_close(); g_held = false; pc.clear(); painted_key.clear(); bd.close(); OLOG("page closed, overlay released\n"); }
            continue;
        }
        int ow = 0, oh = 0;
        jsp_overlay_output_size(&ow, &oh);
        if (ow <= 0 || oh <= 0) { ow = 1280; oh = 720; }
        if (oh > 1080) { ow = int((int64_t)ow * 1080 / oh); oh = 1080; }   // composed at most 1080 lines high; the overlay stretches it
        if (ow != cw || oh != ch) { cw = ow; ch = oh; painted_key.clear(); pc.clear(); }
        v.w = cw; v.h = ch;
        jpui::BackdropOpts o; o.w = cw; o.h = ch;
        bd.start(oart, o);
        bd.poll();
        const std::shared_ptr<const jpui::BackdropPage> page = bd.page();
        const std::string line = bd.log_once();
        if (!line.empty()) OLOG("%s\n", line.c_str());
        const std::string key = v.key();
        bool publish = false;
        if (key != painted_key || (page && !painted_page)) {
            const uint64_t t0 = now_ms();
            jpui::Canvas c; c.make(cw, ch);
            jomb::Res r; r.online = oart.get(); r.art = part; r.jmf = jmf.ok() ? &jmf : nullptr; r.page = page.get();
            try {
                jomb::Painter P(c, r, pc);
                P.paint(v);
                c.straight(pic);
            } catch (...) { OLOG("paint failed; page kept as it was\n"); continue; }
            painted_key = key; painted_page = page != nullptr; br = jomb::busy_rect(v, cw, ch);
            const uint64_t ms = now_ms() - t0;
            if (ms > 120) OLOG("paint %dx%d took %llu ms\n", cw, ch, (unsigned long long)ms);
            publish = true;
        }
        if (br.w > 0 && now_ms() - last_step >= 125) {   // the busy icon: the only motion
            last_step = now_ms(); phase = (phase + 1) % 8;
            jpui::Canvas bc; bc.make(br.w, br.h);
            jomb::paint_busy(bc, phase, part);
            bc.straight(busy_pic);
            publish = true;
        }
        if (!publish) continue;
        {
            std::lock_guard<std::mutex> lk(g_mu);
            if (!g_view_open) continue;   // closed meanwhile: never draw over what replaced the page
            g_held = true;
            if (!jsp_overlay_begin(cw, ch)) continue;
            jsp_overlay_blit_rgba(0, 0, cw, ch, pic.data(), cw * 4);
            if (br.w > 0 && busy_pic.size() == size_t(br.w) * br.h * 4) jsp_overlay_blit_rgba(br.x, br.y, br.w, br.h, busy_pic.data(), br.w * 4);
            jsp_overlay_end();
        }
    }
}
void kick() { g_work = true; g_cv.notify_one(); }   // g_mu held
void start_worker()
{
    if (g_worker_started) return;
    g_worker_started = true;
    try { std::thread(worker).detach(); } catch (...) { OLOG("no worker thread: the pages cannot be drawn\n"); }
}

// ---- data -------------------------------------------------------------------------------------------------------------------------
void read_base()
{
    jomb::Snap s;
    char srv[160] = "", nm[64] = "", cid[24] = ""; int rtt = 0;
    if (jsp_online_repsn_identity(srv, sizeof srv, nm, sizeof nm, cid, sizeof cid, &rtt)) s.server = srv;
    s.offer_mode = jsp_online_1v1_room_mode ? jsp_online_1v1_room_mode() : (setting("JSP_ONLINE_MODE") == "1v1" || setting("JSP_ONLINE_MODE") == "1" ? 1 : 2);
    s.rollback = jpno::flag_on(std::getenv(jpno::kKeyOn));
    s.version = setting("JSP_PORT_VERSION");
    s.version = s.version.empty() ? std::string("J-Stars Victory VS+") : "J-Stars Victory VS+  " + s.version;
    s.recent_on = jorc::enabled(setting("JSP_ONLINE_RECENT").c_str());
    if (s.recent_on) {   // the local file beside play_settings.txt (opt-in), read once per open
        std::string p = jps::io_path();
        const size_t sl = p.find_last_of("\\/");
        p = (sl == std::string::npos ? std::string(".") : p.substr(0, sl)) + "/recent_opponents.txt";
        jorc::RecentStore st;
        st.load_file(p);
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

// ---- actions (outside g_mu: they call into other files) ---------------------------------------------------------------------------
void close_page(const char* why)
{
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_flow.open) g_flow.close(why);
    g_view_open = false; kick();
    for (auto& e : g_flow.events) OLOG("%s\n", e.c_str());
    g_flow.events.clear();
}
void run(const jomb::Action& a)
{
    using jomb::Go;
    switch (a.go) {
    case Go::Leave: close_page("leave"); break;
    case Go::BackToPortMenu:
        close_page("back to Port Settings");
        for (int i = 0; i < 250 && g_held.load(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));   // the worker lets the layer go first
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
        [[fallthrough]];
    case Go::Ranked: case Go::Create: case Go::Search: {
        close_page("hand-off");
        const char* sc = jomb::nav_script(a.go);
        const int ok = sc && jsp_native_nav_start ? jsp_native_nav_start(sc) : 0;
        OLOG("hand-off %s: %s (%s)\n", jomb::go_text(a.go), ok ? sc : "the menus are not driven (no autopilot in this build or one is running): pick it by hand", a.why.c_str());
        break;
    }
    default: break;
    }
}

// ---- the pads ---------------------------------------------------------------------------------------------------------------------
int menu_row()
{
    const uint32_t m = jsp_main_menu_obj();
    if (m < 0x10000u || m >= 0x30000000u || vm_read32(m) != 0x0087D600u) return -1;
    return (int)vm_read32(m + 0x44);
}
void pad(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    const uint64_t now = now_ms();
    bool open;
    { std::lock_guard<std::mutex> lk(g_mu); open = g_flow.open; }
    if (!open) {
        if (port == 0) {
            if (jsp_native_nav_pad) jsp_native_nav_pad(b, lx, ly);   // a hand-off script, when jsp_net_native.cpp's own filter is not installed
            const uint16_t raw = *b, edge = (uint16_t)(raw & ~g_prev_raw);
            g_prev_raw = raw;
            if (g_on && (edge & jomb::B_CROSS)) {
                const bool page_ok = mp_on() ? (mp_page_now() == 1 && !mp_busy()) : true;
                const bool nav = jsp_native_nav_busy && jsp_native_nav_busy();
                if (jomb::open_hub_now(true, jsp_main_list_open() != 0, page_ok, menu_row(), true, nav)) {
                    *b = (uint16_t)(*b & ~jomb::B_CROSS);   // the game never sees this press: its Online Battle list does not open
                    read_base();
                    std::lock_guard<std::mutex> lk(g_mu);
                    g_flow.be = &g_be; g_flow.io = &g_io; g_flow.idle_ms = g_idle_ms;
                    g_flow.open_hub(now);
                    g_flow.update(snap_now(now, true)); g_snap_at = now;
                    g_view = g_flow.view(0, 0); g_view_key = g_view.key(); g_view_open = true;
                    start_worker(); kick();
                    for (auto& e : g_flow.events) OLOG("%s\n", e.c_str());
                    g_flow.events.clear();
                }
            }
        }
        if (g_prev_pad) g_prev_pad(port, b, lx, ly);
        return;
    }
    // open: every port reads an empty report; port 0 drives the page
    const uint16_t raw = *b;
    const uint8_t sx = (uint8_t)*lx, sy = (uint8_t)*ly;
    *b = 0; *lx = 0x80; *ly = 0x80;
    if (port == 0) {
        g_stick = jomb::stick_buttons(sx, sy, g_stick);
        std::vector<jomb::Action> acts;
        {
            std::lock_guard<std::mutex> lk(g_mu);
            g_flow.feed((uint16_t)(raw | g_stick), now);
            if (now - g_snap_at >= 100 || !g_flow.out.empty()) { g_flow.update(snap_now(now, false)); g_snap_at = now; }
            acts = g_flow.take();
            for (auto& e : g_flow.events) OLOG("%s\n", e.c_str());
            g_flow.events.clear();
            if (g_flow.open) {
                jomb::PageView v = g_flow.view(0, 0);
                std::string k = v.key();
                if (k != g_view_key) { g_view = std::move(v); g_view_key = std::move(k); kick(); }
            }
        }
        for (const jomb::Action& a : acts) run(a);
    }
    if (g_prev_pad) g_prev_pad(port, b, lx, ly);
}
void rstick(uint32_t port, uint16_t* rx, uint16_t* ry)
{
    if (g_prev_rstick) g_prev_rstick(port, rx, ry);
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_flow.open) { *rx = 0x80; *ry = 0x80; }
}

}  // namespace

// The overlay layer is shared: jsp_port_menu.cpp draws nothing while this file holds it.
extern "C" int jsp_online_menu_overlay_held(void) { return g_held.load() || g_view_open ? 1 : 0; }
extern "C" int jsp_online_menu_b_on(void) { return g_on ? 1 : 0; }
// Port Settings > Online with the switch on: the new Online Settings page alone (1 = taken; the Port Settings page closes itself).
// Called by jsp_port_menu.cpp's pad filter with its own lock held; this takes g_mu after it (never the other way round).
extern "C" int jsp_online_menu_settings_take(void)
{
    if (!g_on) return 0;
    std::lock_guard<std::mutex> lk(g_mu);
    if (g_flow.open) return 0;
    g_flow.be = &g_be; g_flow.io = &g_io; g_flow.idle_ms = g_idle_ms;
    g_flow.open_settings_only(now_ms());
    g_view = g_flow.view(0, 0); g_view_key = g_view.key(); g_view_open = true;
    start_worker(); kick();
    for (auto& e : g_flow.events) OLOG("%s\n", e.c_str());
    g_flow.events.clear();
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
    g_on = true;
    g_prev_pad = g_cellpad_filter; g_cellpad_filter = pad;
    g_prev_rstick = g_cellpad_rstick_filter; g_cellpad_rstick_filter = rstick;
    OLOG("on (JSP_ONLINE_MENU_B=1): Online Battle opens the layout B hub, Port Settings > Online the new settings page; idle leave %llu s; hand-offs %s, join target %s\n",
         (unsigned long long)(g_idle_ms / 1000), jsp_native_nav_start ? "on" : "MISSING", jsp_discord_join_room ? "on" : "MISSING");
}
