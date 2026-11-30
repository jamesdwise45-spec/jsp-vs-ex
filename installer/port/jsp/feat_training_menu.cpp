/* The two-window Training pause menu (in the style of a fighting game's practice mode menu). On by default; TRAIN_MENU=0: the old pause menu with its Training settings row.
 * Does nothing in a rollback run (jsp_tr_session): Training stays offline only.
 *
 * Start in a Training fight opens the game's own pause menu as before (that is what pauses the fight), but it is not
 * drawn (jsp_game.cpp ui_scale asks train_menu_hide for every HUD draw: the ones inside the pause panel's place go off
 * screen) and the port draws two windows in the middle of the screen on the overlay layer (toolkit 2517):
 *   - the smaller left window, "Training Menu": the categories, then the game's own rows Skill table, Re-select character(s), Return to
 *     main menu. Up / Down move, Cross enters a category or does the row, Circle (or Start) closes the menu.
 *   - the bigger right window: the options of the category the selector is on. They only show (darkened) until Cross
 *     enters the category; then Up / Down move, Left / Right change the value (Cross too), Circle goes back. The
 *     window scrolls when a category has more rows than fit.
 *   - the window that is not in use is darkened; the game's guide strip under them names the buttons.
 * IN-GAME ART ONLY (the owner 2026-11-29, "Redo all in game art"): every panel, band, cursor, star, arrow, glyph and word is the game's own
 * art and its system font SpFt, decoded at run time from the player's disc copy (jsp_train_skin.h; nothing of the game is in the repository).
 * No code-drawn shape and no overlay (Fira) text. The art is read once on a background thread (jsp_train_art_start: from the main menu's
 * first frame, or the first Training pad read); a disc copy that does not give every piece keeps the game's own pause menu with its Training
 * settings row (train_menu_on 0), never a drawn stand-in.
 * "Close menu" and "Restart" are not rows any more. The rows that belong to the game are done by the game: the
 * port walks the hidden pause menu's selector to that row (Down presses until jsp_tr_pause_info says it is there) and
 * presses Cross; the game's own Yes / No box and Skill table then show as always, and our windows come back if the
 * pause list does. Closing is Cross on the hidden "Close menu".
 * The values are jsp_game.cpp's Training settings (jsp_tr_flag) and feat_training_opts.cpp's (train_opt_value /
 * train_opt_reset). TRAIN_MENU_LOG=1 logs the steps.
 * GHOST EXTENSION POINT: the weak jsp_ghost_menu_* hooks below. No build defines them today, so there is no Ghost category; the GT0 lane
 * defines them in feat_ghost_training.cpp and the category appears after "CPU Settings", painted like the others (jsp_train_skin.h).
 * The addresses and the pause menu's layout are the US disc's (the build the port is lifted from).
 */
#include <atomic>
#include <condition_variable>
#include <memory>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "jsp_region.h"
// US only for now (jsp_region.h): the two-window Training menu sits on hooks, guest addresses and lifted functions of the US 1.00 code, so an EU build
// compiles none of this file. Its callers (jsp_game.cpp, the other feat_*.cpp) reach it through weak symbols, which an EU build
// leaves null: the feature is simply absent; its lift hooks are in the US lift only (firstrun.py, lift_game_hooks.json).
#if JSP_US_CODE
#include "jsp_train_skin.h"   // before windows.h (std::min / std::max)
#include "jsp_ghost_gt.h"     // GT1: jgt::Panel (the ghost screens' data) and the explainer text
#include "jsp_ghost_ui.h"     // creative control (lane 5): jgw::Model, the Ghost Workshop
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include "ppu_recomp.h"
#include "jsp_overlay_api.h"

extern "C" int jsp_tr_active(void);                       // jsp_game.cpp: plain Training
extern "C" int jsp_tr_pause_info(int* depth, int* row);   // the game's pause menu: depth 0 = its list, row from 1
extern "C" void jsp_tr_pause_set_row(int row);            // puts the hidden list's selector on a row
extern "C" int jsp_tr_flag(int which, int set);           // 0 Unlimited Stamina, 1 Free Camera, 2 Hide HUD, 3 Group Camera
extern "C" int jsp_tr_has_groupcam(void);
extern "C" int train_opt_value(int what, int set);        // feat_training_opts.cpp: 0 CPU Level, 1 CPU Behavior, 2 Support cooldown off, 3 Infinite Victory Burst
extern "C" void train_opt_reset(int kind);                // 1 start positions, 2 close together, 3 the CPU to Player 1, 4 saved positions, 5 save now
extern "C" int train_opt_saved(void);                     // positions are saved in this fight
extern "C" int train_opt_on(void);                        // 0 with TRAIN_OPTS=0: the rows of that file are left out
extern "C" int jsp_tr_fight(void);                        // jsp_game.cpp: the fight HUD is up
extern "C" __attribute__((weak)) int jsp_fight_end_state(void);   // jsp_fight_hash.cpp: the round result (-1 unknown, 0 running, 1-3 decided)
extern "C" int jsp_tr_session(void);                      // jsp_game.cpp: an online session is on or its ticks are run again: this menu stays away
extern "C" const char* ppu_vfs_root;                      // ppu_fs.cpp: the folder holding PS3_GAME (the disc copy the game reads)
// The other users of the one overlay layer (weak: a build without them has none). While one holds the layer the windows are not drawn
// (they come back with the next pulse once it is free) and the layer is not closed from here.
extern "C" __attribute__((weak)) int jsp_port_menu_overlay_held(void);
extern "C" __attribute__((weak)) int jsp_net_overlay_held(void);
// The same game art when another menu has read it already (one copy): the after-match menu's and the online menus'.
extern "C" __attribute__((weak)) const jpart::Art* jsp_net_pick_art(void);
extern "C" __attribute__((weak)) const jpart::Art* jsp_online_menu_after_art(void);
// GHOST EXTENSION POINT (GT0, feat_ghost_training.cpp; offline only like everything here). Absent (today): no Ghost category.
//   jsp_ghost_menu_rows()        rows of the Ghost category (0 = none), asked once when the menu model is built
//   jsp_ghost_menu_label(i)      row i's label (ASCII; drawn in SpFt)          jsp_ghost_menu_help(i)  its help line (or null)
//   jsp_ghost_menu_value(i)      row i's value text now (ASCII)                 jsp_ghost_menu_change(i, dir)  Left (-1) / Right, Cross (+1)
extern "C" __attribute__((weak)) int jsp_ghost_menu_rows(void);
extern "C" __attribute__((weak)) const char* jsp_ghost_menu_label(int row);
extern "C" __attribute__((weak)) const char* jsp_ghost_menu_help(int row);
extern "C" __attribute__((weak)) const char* jsp_ghost_menu_value(int row);
extern "C" __attribute__((weak)) void jsp_ghost_menu_change(int row, int dir);
// GT0 additions (feat_ghost_training.cpp): the model is built again when jsp_ghost_menu_gen() moves (a ghost match begins or ends, the list
// changes); rows can sit in more than one category; each row is a value, an action (Cross), a read-only line or locked; after a change or
// an action jsp_ghost_menu_go() may name one of the game's own pause rows to do (4 Re-select: a ghost match starts from Character Select);
// the help line is asked live (it can say the situation or the consent text); jsp_ghost_menu_closed() when the windows go.
extern "C" __attribute__((weak)) int jsp_ghost_menu_gen(void);
extern "C" __attribute__((weak)) int jsp_ghost_menu_match(void);        // 1: this fight is a ghost match (a standard match)
extern "C" __attribute__((weak)) int jsp_ghost_menu_cats(void);         // categories of the ghost rows (0 or 1: one "Ghost")
extern "C" __attribute__((weak)) const char* jsp_ghost_menu_cat_name(int cat);
extern "C" __attribute__((weak)) int jsp_ghost_menu_cat(int row);
extern "C" __attribute__((weak)) int jsp_ghost_menu_kind(int row);      // 0 value, 1 action, 2 read-only, 3 locked
extern "C" __attribute__((weak)) int jsp_ghost_menu_go(void);
extern "C" __attribute__((weak)) void jsp_ghost_menu_closed(void);
extern "C" __attribute__((weak)) void jsp_ghost_menu_opened(int game_row);   // the windows came up: the game's pause list is back on this row
/* GT1 (feat_ghost_training.cpp): everything the ghost screens show; the "Fight <alias> (Level)" label is set when a ghost can be fought */
extern "C++" __attribute__((weak)) bool jsp_ghost_gt_panel2(jgt::Panel* p);
/* GHOST CREATIVE CONTROL (lane 5; GHOST_CREATIVE_CONTROL_DESIGN.md 10, 10A, L.5). The glue (lane 4, feat_ghost_training.cpp) owns one
 * jgw::Model (jsp_ghost_ui.h) and opens it from "My Ghost..."; while it is active (the Workshop is open, or a Why? card came from an
 * after-match Advice row) this menu draws the Workshop (jsp_train_skin.h GHOST WORKSHOP) and gives it the pad. Absent hooks: no Workshop.
 *   jsp_ghost_ws()            the Model (nullptr: none)
 *   jsp_ghost_menu_keys(row)  a ghost row's extra buttons (jgt::RowKeys: 1 Square, 2 Triangle, 4 Select); jsp_ghost_menu_change(row, dir)
 *                             then gets dir 3 Square, 4 Triangle, 5 Select (the jgw::Key numbers) besides -1 / +1 / +2 */
extern "C++" __attribute__((weak)) jgw::Model* jsp_ghost_ws(void);
extern "C" __attribute__((weak)) int jsp_ghost_menu_keys(int row);

static int envi_a(const char* k, int d) { const char* e = std::getenv(k); return e && *e ? std::atoi(e) : d; }
/* ---- the game's art: read once, kept for the process ---- */
static std::atomic<const jptskin::Set*> g_tm_set{ nullptr };
static std::atomic<int> g_tm_art{ 0 };   /* 0 not started, 1 reading, 2 every piece there, 3 not usable (the game's own pause menu is kept) */
extern "C" void jsp_train_art_start(void)
{
    int z = 0;
    if (!g_tm_art.compare_exchange_strong(z, 1)) return;
    std::string dir = ppu_vfs_root && *ppu_vfs_root ? ppu_vfs_root : ".";
    while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
    dir += "/PS3_GAME/USRDIR/data/PS3";
    std::thread([dir] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const unsigned long long t0 = GetTickCount64();
        std::vector<std::string> log;
        jptskin::Set* s = nullptr;
        // a failure here (std::bad_alloc on an odd archive, anything thrown) must not end the game on this detached thread
        try {
            jpart::DirIo io(dir);
            s = new jptskin::Set();   /* kept for the process (read by the pad thread's draws and the menu pages' label) */
            const jpart::Art* shared = jsp_net_pick_art ? jsp_net_pick_art() : nullptr;
            if (!shared && jsp_online_menu_after_art) shared = jsp_online_menu_after_art();
            if (shared) { s->art = shared; log.push_back("pause art shared with the after-match / online menus"); }
            else s->art = new jpart::Art(jpart::load_art(io, log));
            s->extra = jptskin::load_extra(io, log);
            jptskin::load_words(io, s->words, log);
            /* STYLE A (lane menu-a): the Main Menu's screen parts and the two cut-out faces; optional (the two-window look stays without them) */
            if (envi_a("TRAIN_MENU_STYLE", 1) == 1) {
                jpart::MenuA* m = new jpart::MenuA(jpart::load_menu_a(io, log));
                s->menu = m;
                s->faces = new jlface::Faces(jlface::build_all(*m, s->art ? &s->art->font : nullptr));
                /* the faces hold their own letters: the source label pictures (about 6 MB) are not needed any more */
                std::vector<jpart::LabelSrc>().swap(m->chrome_off); std::vector<jpart::LabelSrc>().swap(m->chrome_on); std::vector<jpart::LabelSrc>().swap(m->gold);
                for (const jlface::Face* f : { &s->faces->off, &s->faces->on, &s->faces->gold }) for (const std::string& l : f->log) log.push_back("face: " + l);
                log.push_back("Style A: frame " + std::string(m->frame_ok() ? "yes" : "no") + "; " + s->faces->summary());
            }
        } catch (...) { log.push_back("art not read (error)"); }
        for (const std::string& l : log) std::printf("[trainmenu] art: %s\n", l.c_str());
        const bool ok = s && s->usable();
        std::printf("[trainmenu] game art: %s; %s; %zu words (%llu ms): %s\n", s && s->art ? s->art->summary().c_str() : "none",
                    s ? s->extra.summary().c_str() : "", s ? s->words.size() : (size_t)0, GetTickCount64() - t0,
                    ok ? "the Training menu draws in it" : "not every piece; the game's own pause menu is kept for Training");
        std::fflush(stdout);
        if (s) g_tm_set.store(s, std::memory_order_release);
        g_tm_art.store(ok ? 2 : 3, std::memory_order_release);
    }).detach();
}
/* the set when every piece is there, else null */
static const jptskin::Set* tm_set() { return g_tm_art.load(std::memory_order_acquire) == 2 ? g_tm_set.load(std::memory_order_acquire) : nullptr; }

/* The pictures the port adds to the main menu (feat_menu_pages.cpp), in the game's font: kind 0 / 1 a row label light / dark (300 x 43), 2 the
 * page title (512 x 64), 3 the help bar's watermark (1024 x 128); DXT5 bytes, null until the font is read. Made once per kind and text (the
 * language does not change in a run). */
extern "C" const uint8_t* jsp_train_menu_pic(int kind, const char* text_utf8)
{
    if (g_tm_art.load(std::memory_order_acquire) < 2 || !text_utf8 || kind < 0 || kind > 3) return nullptr;
    const jptskin::Set* s = g_tm_set.load(std::memory_order_acquire);
    if (!s || !s->art || !s->art->font.ok()) return nullptr;
    /* FIX (review): never destroyed (as PaintShared below): the main menu's pages may still ask for a picture while exit() runs */
    static std::mutex& mu = *new std::mutex; static std::vector<std::pair<std::string, std::vector<uint8_t>>>& made = *new std::vector<std::pair<std::string, std::vector<uint8_t>>>;
    const std::string key = std::to_string(kind) + '\x1f' + text_utf8;
    std::lock_guard<std::mutex> lk(mu);
    for (const auto& m : made) if (m.first == key) return m.second.data();
    static const int st[4] = { jptskin::LIGHT, jptskin::DARK, jptskin::TITLE, jptskin::MARK };
    const jptskin::StyleSpec sp = jptskin::style_spec(st[kind]);
    /* STYLE A: the game's own cut-out faces when they were read, else SpFt styled like them */
    std::vector<uint8_t> px = s->faces ? jptskin::face_rgba(*s->faces, text_utf8, st[kind]) : std::vector<uint8_t>();
    if (px.empty()) px = jptskin::styled_rgba(s->art->font, text_utf8, st[kind]);
    made.emplace_back(key, jptskin::dxt5_encode(px, sp.W, sp.H));
    std::printf("[trainmenu] menu picture %d \"%s\" drawn in the game's font\n", kind, text_utf8); std::fflush(stdout);
    return made.back().second.data();
}

/* The in-fight pieces of Training, put on the overlay layer by their owners inside a drawing they opened with jsp_overlay_begin(1280, 720):
 * the key line and the short messages (feat_training_opts.cpp) and the readout (jsp_game.cpp). Painted from the game's art when their text
 * changes, cached, blitted. 0 = not drawn (the art is not there: nothing is drawn rather than a stand-in). */
static void tm_blit(const jptskin::Pic& p) { if (!p.px.empty()) jsp_overlay_blit_rgba(p.x, p.y, p.w, p.h, p.px.data(), p.w * 4); }
extern "C" int jsp_train_keyline_blit(void)
{
    if (g_tm_art.load(std::memory_order_acquire) < 2) return 0;
    const jptskin::Set* s = g_tm_set.load(std::memory_order_acquire);
    if (!s || !jptskin::keys_ok(*s)) return 0;
    static std::mutex& mu = *new std::mutex; static jptskin::Pic& pic = *new jptskin::Pic; static bool made = false;   /* never destroyed (exit() under a blit) */
    std::lock_guard<std::mutex> lk(mu);
    if (!made) { pic = jptskin::paint_keyline(*s); made = true; }
    tm_blit(pic);
    return 1;
}
extern "C" int jsp_train_toast_blit(const char* text)
{
    if (g_tm_art.load(std::memory_order_acquire) < 2 || !text) return 0;
    const jptskin::Set* s = g_tm_set.load(std::memory_order_acquire);
    if (!s || !jptskin::fight_ok(*s)) return 0;
    static std::mutex& mu = *new std::mutex; static jptskin::Pic& pic = *new jptskin::Pic; static std::string& key = *new std::string;   /* never destroyed (exit() under a blit) */
    std::lock_guard<std::mutex> lk(mu);
    if (key != text || pic.px.empty()) { pic = jptskin::paint_toast(*s, text); key = text; }
    tm_blit(pic);
    return 1;
}
extern "C" int jsp_train_readout_blit(const char* l1, const char* l2)
{
    if (g_tm_art.load(std::memory_order_acquire) < 2 || !l1 || !l2) return 0;
    const jptskin::Set* s = g_tm_set.load(std::memory_order_acquire);
    if (!s || !jptskin::fight_ok(*s)) return 0;
    static std::mutex& mu = *new std::mutex; static jptskin::Pic& pic = *new jptskin::Pic; static std::string& key = *new std::string;   /* never destroyed (exit() under a blit) */
    const std::string k = std::string(l1) + '\n' + l2;
    std::lock_guard<std::mutex> lk(mu);
    if (key != k || pic.px.empty()) { pic = jptskin::paint_readout(*s, l1, l2); key = k; }
    tm_blit(pic);
    return 1;
}

namespace {
int envi(const char* k, int d) { const char* e = std::getenv(k); return e && *e ? std::atoi(e) : d; }
bool enabled() { static const bool v = envi("TRAIN_MENU", 1) != 0; return v; }
bool logon() { static const bool v = envi("TRAIN_MENU_LOG", 0) == 1; return v; }
bool layer_free() { return !(jsp_port_menu_overlay_held && jsp_port_menu_overlay_held()) && !(jsp_net_overlay_held && jsp_net_overlay_held()); }

enum { B_SELECT = 0x0001, B_START = 0x0008, B_UP = 0x0010, B_RIGHT = 0x0020, B_DOWN = 0x0040, B_LEFT = 0x0080, B_CIRCLE = 0x2000, B_CROSS = 0x4000,
       B_L1 = 0x0400, B_R1 = 0x0800, B_TRIANGLE = 0x1000, B_SQUARE = 0x8000 };   /* the last four: the Ghost Workshop's added keys (design 10) */
using jptskin::Cat; using jptskin::Opt;
using jptskin::K_ONOFF; using jptskin::K_STARS; using jptskin::K_BEHAVIOR; using jptskin::K_ACTION; using jptskin::K_GHOST;
using jptskin::V_STARS; using jptskin::V_BEHAVIOR; using jptskin::V_STAMINA; using jptskin::V_COOLDOWN; using jptskin::V_BURST; using jptskin::V_FREECAM;
using jptskin::V_GROUPCAM; using jptskin::V_HIDEHUD; using jptskin::V_RESET_START; using jptskin::V_RESET_CLOSE; using jptskin::V_CALL; using jptskin::V_SAVE;
using jptskin::V_RESET_SAVED; using jptskin::V_GHOST0;

/* the categories and rows (jsp_train_skin.h build_model: the same rows as before the re-skin); built once, after the art is there (the
 * game's own row names come from it). Only called while tm_set() is non-null. */
const std::vector<Cat>& cats()
{
    static std::vector<Cat>& c = *new std::vector<Cat>;   /* never destroyed: the pad thread may still read it while exit() runs */
    static int built = -2;
    const int gen = jsp_ghost_menu_gen ? jsp_ghost_menu_gen() : -1;   /* GT0: built again when the ghost side changes */
    if (built == gen && !c.empty()) return c;
    built = gen;
    c = [] {
        jptskin::Flags f;
        f.opts = train_opt_on() != 0;   /* TRAIN_OPTS=0: the rows that feat_training_opts.cpp does are not shown (they would do nothing) */
        f.groupcam = jsp_tr_has_groupcam() != 0;
        f.ghost_rows = jsp_ghost_menu_rows ? jsp_ghost_menu_rows() : 0;   /* GHOST EXTENSION POINT */
        if (f.ghost_rows < 0 || f.ghost_rows > 32) f.ghost_rows = 0;
        for (int i = 0; i < f.ghost_rows; i++) {
            const char* l = jsp_ghost_menu_label ? jsp_ghost_menu_label(i) : nullptr; const char* h = jsp_ghost_menu_help ? jsp_ghost_menu_help(i) : nullptr;
            f.ghost_labels.push_back(l ? l : "Ghost"); f.ghost_help.push_back(h ? h : "");
            f.ghost_cat.push_back(jsp_ghost_menu_cat ? jsp_ghost_menu_cat(i) : 0);
        }
        const int nc = jsp_ghost_menu_cats ? jsp_ghost_menu_cats() : 0;
        for (int k = 0; k < nc && k < 8; k++) { const char* n = jsp_ghost_menu_cat_name ? jsp_ghost_menu_cat_name(k) : nullptr; f.ghost_cat_names.push_back(n ? n : "Ghost"); }
        f.ghost_match = f.ghost_rows > 0 && jsp_ghost_menu_match && jsp_ghost_menu_match() != 0;
        return jptskin::build_model(f, tm_set()); }();
    return c;
}

int value_of(int id)
{
    switch (id) {
    case V_STARS: return train_opt_value(0, -1);
    case V_BEHAVIOR: return train_opt_value(1, -1);
    case V_STAMINA: return jsp_tr_flag(0, -1);
    case V_COOLDOWN: return train_opt_value(2, -1) ? 1 : 0;   /* FIX (test15 report): the row is "Infinite Support": On = no cooldown */
    case V_BURST: return train_opt_value(3, -1);
    case V_FREECAM: return jsp_tr_flag(1, -1);
    case V_HIDEHUD: return jsp_tr_flag(2, -1);
    case V_GROUPCAM: return jsp_tr_flag(3, -1);
    default: return 0;
    }
}
void change(const Opt& o, int dir)
{
    const int v = value_of(o.id);
    switch (o.id) {
    case V_STARS: train_opt_value(0, (v + (dir < 0 ? 5 : 1)) % 6); break;
    case V_BEHAVIOR: if (train_opt_value(0, -1) == 0) train_opt_value(1, (v + (dir < 0 ? 3 : 1)) % 4); break;
    case V_STAMINA: jsp_tr_flag(0, !v); break;
    case V_COOLDOWN: train_opt_value(2, !v); break;   /* Infinite Support On = the no-cooldown switch set */
    case V_BURST: train_opt_value(3, !v); break;
    case V_FREECAM: jsp_tr_flag(1, !v); break;
    case V_HIDEHUD: jsp_tr_flag(2, !v); break;
    case V_GROUPCAM: jsp_tr_flag(3, !v); break;
    default: if (o.kind == K_GHOST && jsp_ghost_menu_change) jsp_ghost_menu_change(o.id - V_GHOST0, dir); break;   /* GHOST EXTENSION POINT */
    }
}

/* ---- state ---- */
volatile bool g_shown = false;   /* our windows are up */
volatile bool g_cover = false;   /* the game's pause panel is not drawn (the render thread reads it in train_menu_hide): while our windows are
                                  * up and while the hidden selector is walked to a row */
int g_cat = 0, g_focus = 0, g_row = 0, g_scroll = 0;
uint16_t g_prev = 0xFFFF;
int g_hold_dir = 0, g_hold = 0;
/* a row of the game's own pause menu being done: walk to it, press Cross, then wait for the game to act */
int g_goal = 0, g_tries = 0; uint16_t g_btn = 0; unsigned long long g_until = 0, g_next = 0, g_sent = 0;
bool g_final = false;
int g_reset_after_close = 0;
/* 2 Players: the game's pause list answers only the pad that opened it. Whose Start came last is
 * noted; when the pause is Player 2's, the presses meant for the game go out on Player 2's pad too, and while one of
 * the game's own screens is up (its Yes / No box, the Skill Table) Player 1's presses are passed on to that pad. */
unsigned long long g_start_ms[2] = { 0, 0 };
uint16_t g_start_prev[2] = { 0, 0 };
int g_owner = 0;                     /* the pad that opened this pause (0 Player 1, 1 Player 2) */
bool g_owner_known = false;          /* taken when the pause came up, kept until it is over (the windows come and go meanwhile) */
bool g_skill_mirror = false;         /* the Skill Table was opened from a pause of Player 2's: until the list is back */
bool g_skill_away = false;           /* ... and the list has been away since (it stays up for some frames after the Cross) */
uint16_t g_p1_b = 0, g_p1_lx = 128, g_p1_ly = 128;   /* Player 1's pad as it was read this frame */
unsigned long long g_drawn_at = 0;   /* the last draw (the windows are put on the layer again every kReblitMs, in case another user took it) */
unsigned long long g_left_at = 0;   /* when the game left its pause list (our windows and the cover go a moment later) */
unsigned long long g_gone_since = 0;   /* since when the pause info has read "no pause" (a blink of one poll is not the end of the pause) */
bool g_asked = false;                  /* go() asked the game for one of its rows: its list leaves for real */
const unsigned long long kReblitMs = 250;
jptskin::Resume g_resume;              /* FIX (g4): a re-show after a long blink keeps the focus window */
jptskin::AfterMatch g_after;           /* FIX (g15): the game's after-match list is not its pause list: no windows over it */
bool g_after_said = false;

/* ---- drawing: three pictures (left window, right window, guide strip) painted from the game's art when what they show changes, then put on
 * the overlay layer in the 1280 x 720 layout space (stretched to the output). A paint is about 20-30 ms on the desk (train_skin_test); a
 * re-blit of the cached pictures is a copy. ---- */
struct Cached { std::string key; jptskin::Pic pic; };
/* g_pl, g_pr, g_pg, g_ph and g_back / g_back_key (STYLE A: the back pictures) are the paint worker's caches: in PaintShared below */

jptskin::View make_view(const jptskin::Set& S)
{
    const std::vector<Cat>& cs = cats();
    if (g_cat >= (int)cs.size()) g_cat = 0;
    const Cat& cat = cs[(size_t)g_cat];
    jptskin::View v;
    v.cat = g_cat; v.focus = g_focus;
    if (jsp_ghost_menu_match && jsp_ghost_menu_match()) v.ltitle = "Ghost Match";   /* GT0: a standard match against a ghost */
    for (const Cat& c : cs) { v.cats.push_back(c.name); v.cat_game.push_back(c.game_row ? 1 : 0); }
    v.rtitle = cat.name; v.about = cat.about;
    const int n = (int)cat.opts.size();
    if (n) {
        if (g_row >= n) g_row = n - 1;
        if (g_row < g_scroll) g_scroll = g_row;
        const int rr = jptskin::right_rows(S);
        if (g_row >= g_scroll + rr) g_scroll = g_row - rr + 1;
    }
    v.sel = g_row; v.scroll = g_scroll;
    const int stars = train_opt_value(0, -1);
    static const char* const beh[4] = { "Stand", "Guard", "Jump", "Attack" };
    for (const Opt& o : cat.opts) {
        jptskin::Row r; r.label = o.label; r.kind = o.kind;
        switch (o.kind) {
        case K_STARS: r.stars = value_of(o.id); break;
        case K_BEHAVIOR: r.locked = stars > 0; r.value = r.locked ? "Fights" : beh[value_of(o.id) & 3]; break;   /* a fighting CPU has no dummy behaviour */
        case K_ACTION: if (o.id == V_RESET_SAVED && !train_opt_saved()) { r.value = "Nothing saved"; r.dim_value = true; } break;
        case K_GHOST: {
            const int gi = o.id - V_GHOST0, gk = jsp_ghost_menu_kind ? jsp_ghost_menu_kind(gi) : 0;
            const char* t = jsp_ghost_menu_value ? jsp_ghost_menu_value(gi) : nullptr; r.value = t ? t : "";
            if (gk == 1) r.kind = K_ACTION;          /* Cross + the row's word */
            else if (gk == 2) r.noarrows = true;     /* a read-only line */
            else if (gk == 3) r.locked = true;       /* locked (2 Players, offline only, ...) */
            break; }
        default: r.value = value_of(o.id) ? "On" : "Off"; break;
        }
        v.rows.push_back(r);
    }
    /* STYLE A: purple strips and a gold "Ghost" title on the Ghost screens; the help bar shows the category's line on the left */
    bool ghost_cat = false; for (const Opt& o : cat.opts) ghost_cat = ghost_cat || o.kind == K_GHOST;
    const bool gm = jsp_ghost_menu_match && jsp_ghost_menu_match();
    v.comic = (ghost_cat || gm) ? 5 : 0;
    v.gold = gm ? "Ghost Match" : ghost_cat ? "Ghost" : "";
    /* GT1 (jsp_ghost_gt_panel2): the ghost's style tags right of the Ghost panel's header; the one-card explainer (first time, on the
     * "Fight <alias>" row, where GT0 shows it) as three lines in the help bar */
    jgt::Panel gp; bool have_gp = false;
    if (ghost_cat && jsp_ghost_gt_panel2) { jsp_ghost_gt_panel2(&gp); have_gp = true; }
    if (have_gp && !gp.tags.empty()) v.tags = jgt::tags_text(gp.tags);
    const bool card = have_gp && gp.explainer_due && !gm && g_focus == 1 && g_row == 0 && n && cat.opts[0].kind == K_GHOST;
    if (g_focus == 0) v.help = cat.about;
    if (g_focus == 1 && n) {
        const Opt& so = cat.opts[(size_t)g_row];
        v.help = so.help;
        if (so.kind == K_GHOST && jsp_ghost_menu_help) { const char* h = jsp_ghost_menu_help(so.id - V_GHOST0); if (h) v.help = h; }   /* GT0: live */
        if (card && S.style_a()) v.help = std::string(jgt::kExplain[0]) + "\n" + jgt::kExplain[1] + "\n" + jgt::kExplain[2];   /* the card (it is marked seen by GT0) */
    }
    /* the game's guide strip: its glyphs and its words (Confirm, Back, Switch, Close menu) */
    const std::string confirm = S.word("BUT_000", "Confirm"), back = S.word("BUT_013", "Back"), sw = S.word("BUT_045", "Switch"), close = S.word("PAU_000", "Close menu");
    if (g_focus == 0) v.guide = { { jpart::PG_CROSS, -1, confirm }, { jpart::PG_CIRCLE, -1, close } };
    else if (n && (cat.opts[(size_t)g_row].kind == K_ACTION || (cat.opts[(size_t)g_row].kind == K_GHOST && jsp_ghost_menu_kind && jsp_ghost_menu_kind(cat.opts[(size_t)g_row].id - V_GHOST0) == 1))) v.guide = { { jpart::PG_CROSS, -1, confirm }, { jpart::PG_CIRCLE, -1, back } };
    else v.guide = { { jpart::PG_LEFT, jpart::PG_RIGHT, sw }, { jpart::PG_CIRCLE, -1, back } };
    if (g_focus == 1 && n && cat.opts[(size_t)g_row].kind == K_GHOST && jsp_ghost_menu_keys) v.extra_keys = jsp_ghost_menu_keys(cat.opts[(size_t)g_row].id - V_GHOST0);   /* creative control */
    return v;
}

/* GT1 (the owner's "3 presses or fewer" first flow, asked by gt0): the first pause of the session in a Training fight opens on the Ghost
 * category with its first row ("Fight <alias> (Level)") selected, when a ghost can be fought: Start, Cross, Cross on the game's Restart box.
 * Every later pause opens as before. TRAIN_MENU_GHOST_FIRST=0 turns it off. */
void first_open_ghost()
{
    static bool done = false;
    if (done || !jsp_tr_active()) return;
    done = true;
    if (envi("TRAIN_MENU_GHOST_FIRST", 1) == 0 || !jsp_ghost_gt_panel2 || (jsp_ghost_menu_match && jsp_ghost_menu_match())) return;
    jgt::Panel p; jsp_ghost_gt_panel2(&p);
    if (p.fight_label.empty()) return;   /* no ghost that can be fought */
    const std::vector<Cat>& cs = cats();
    for (size_t i = 0; i < cs.size(); i++) {
        if (cs[i].opts.empty() || cs[i].opts[0].kind != K_GHOST) continue;
        g_cat = (int)i; g_focus = 1; g_row = 0; g_scroll = 0;
        std::printf("[trainmenu] first pause: opens on the ghost row \"%s\"\n", p.fight_label.c_str()); std::fflush(stdout);
        return;
    }
}

/* FIX (review M2, in-game run "after" 2026-11-29: 16-47 ms per view change on the pad-read thread on a busy PC): the pictures are painted
 * on a worker thread. draw() builds the view (game hooks: pad thread), hands it over and blits the newest finished pictures; the pad
 * read never waits for a paint. The worker keeps the per-picture caches (g_pl ... above). */
struct Ready { std::vector<jptskin::Pic> back; jptskin::Pic l, r, h, g; bool a = false; };
/* FIX (review S1): everything the detached worker touches lives in one object that is never destroyed (as jsp_online_menu.cpp's
 * Shared): the port leaves through exit(), and the statics are torn down while a paint may still be running. */
struct PaintShared {
    Cached pl, pr, pg, ph;
    std::vector<jptskin::Pic> back; std::string back_key;
    std::mutex mu; std::condition_variable cv;
    std::shared_ptr<const jptskin::View> pending;            /* the newest view to paint (older ones are skipped) */
    std::shared_ptr<const Ready> ready;                      /* the newest painted pictures */
    /* GHOST WORKSHOP: its own view and pictures (the same worker paints them) */
    std::shared_ptr<const struct WsReady> ws_ready; std::shared_ptr<const jptskin::WsView> ws_pending; unsigned long long ws_gen = 0;
    Cached wcard, wpanel, wsel, whelp, wguide, wtoast; std::vector<jptskin::Pic> wback; std::string wdlg_key;
    std::vector<jptskin::Pic> wdlg, wdlg_in; std::shared_ptr<const jptskin::WsSprites> wspr;
};
/* the Workshop's painted pictures; dialog: the card / setup step with its numbers counting up (6 frames, count 0..1), dialog_in: its
 * scale-in (4 frames); geom: where everything is */
struct WsReady { std::vector<jptskin::Pic> back; jptskin::Pic card, panel, sel, help, guide, toast; std::vector<jptskin::Pic> dialog, dialog_in; std::string dlg_key, toast_text;
                 jptskin::WsGeom geom; std::shared_ptr<const jptskin::WsSprites> spr; std::shared_ptr<const jptskin::WsView> view; };
PaintShared& g_ps = *new PaintShared;   // never freed (see above)
Cached &g_pl = g_ps.pl, &g_pr = g_ps.pr, &g_pg = g_ps.pg, &g_ph = g_ps.ph;
std::vector<jptskin::Pic>& g_back = g_ps.back; std::string& g_back_key = g_ps.back_key;
std::mutex& g_pmu = g_ps.mu; std::condition_variable& g_pcv = g_ps.cv;
std::shared_ptr<const jptskin::View>& g_pending = g_ps.pending;
std::shared_ptr<const Ready>& g_ready = g_ps.ready;
unsigned long long g_ready_gen = 0, g_blit_gen = 0, g_clear_gen = 0;
bool g_worker = false;

/* ---- GHOST WORKSHOP: the worker's half (paints; jsp_train_skin.h GHOST WORKSHOP) ---- */
/* the Training menu's guide strip in the Workshop's glyph numbers, plus a ghost row's extra buttons */
std::vector<jptskin::WsKey> guide_keys(const jptskin::View& v)
{
    std::vector<jptskin::WsKey> k;
    for (const jpskin::Guide& g : v.guide) {
        const int gl = g.glyph == jpart::PG_CROSS ? 0 : g.glyph == jpart::PG_CIRCLE ? 1 : (g.glyph == jpart::PG_UP || g.glyph == jpart::PG_DOWN) ? 2 : 3;
        if (gl == 1) {   /* the extra buttons before Back */
            if (v.extra_keys & jgt::kKeyTriangle) k.push_back({ 5, "Why?" });
            if (v.extra_keys & jgt::kKeySquare) k.push_back({ 4, "Use suggested" });
            if (v.extra_keys & jgt::kKeySelect) k.push_back({ 6, "Reset" });
        }
        k.push_back({ gl, g.s });
    }
    return k;
}
/* the dialog's frames: its numbers counting up, and its scale-in (from the first) */
constexpr int kDlgCount = 6, kDlgIn = 4;
void paint_ws(const jptskin::Set& S, const std::shared_ptr<const jptskin::WsView>& wv, unsigned long long cg)
{
    PaintShared& P = g_ps; const jptskin::WsView& v = *wv;
    LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
    if (!P.wspr) P.wspr = std::make_shared<const jptskin::WsSprites>(jptskin::ws_sprites(S));
    if (P.wback.empty()) P.wback = jptskin::paint_ws_back(S, v);
    { const std::string k = v.key_card(); if (k != P.wcard.key) { P.wcard.pic = jptskin::paint_ws_card(S, v); P.wcard.key = k; } }
    { const std::string k = v.key_panel(); if (k != P.wpanel.key) { P.wpanel.pic = jptskin::paint_ws_panel(S, v); P.wpanel.key = k; }
      if (k != P.wsel.key) { P.wsel.pic = jptskin::paint_ws_sel_row(S, v); P.wsel.key = k; } }   /* the selected row's words over the cursor sweep (lane 5b) */
    { const std::string k = v.help; if (k != P.whelp.key || P.whelp.pic.px.empty()) { P.whelp.pic = jptskin::paint_ws_help(S, v.help); P.whelp.key = k; } }
    { std::string k; for (const jptskin::WsKey& w : v.keys) k += std::to_string(w.glyph) + w.word + '\x1f';
      if (k != P.wguide.key) { P.wguide.pic = jptskin::paint_ws_guide(S, v.keys); P.wguide.key = k; } }
    { const std::string& k = v.toast; if (k != P.wtoast.key) { P.wtoast.pic = k.empty() ? jptskin::Pic() : jptskin::paint_ws_toast(S, k); P.wtoast.key = k; } }
    const bool dlg = v.screen == jgw::kScrWhy || v.screen == jgw::kScrProgress || v.screen == jgw::kScrSetup;
    { const std::string k = dlg ? v.key_dialog() : std::string();
      if (k != P.wdlg_key) {
          P.wdlg.clear(); P.wdlg_in.clear();
          if (dlg) {
              for (int i = 0; i < kDlgCount; i++) P.wdlg.push_back(jptskin::paint_ws_dialog(S, v, float(i) / float(kDlgCount - 1)));
              static const float sc[kDlgIn] = { 0.55f, 0.78f, 0.92f, 0.98f };
              if (!P.wdlg.empty() && !P.wdlg[0].px.empty()) for (float s : sc) P.wdlg_in.push_back(jptskin::scale_pic(P.wdlg[0], s));
          }
          P.wdlg_key = k; } }
    auto r = std::make_shared<WsReady>();
    r->back = P.wback; r->card = P.wcard.pic; r->panel = P.wpanel.pic; r->sel = P.wsel.pic; r->help = P.whelp.pic; r->guide = P.wguide.pic; r->toast = P.wtoast.pic; r->toast_text = v.toast;
    r->dialog = P.wdlg; r->dialog_in = P.wdlg_in; r->dlg_key = P.wdlg_key; r->geom = jptskin::ws_geom(S, v); r->spr = P.wspr; r->view = wv;
    QueryPerformanceCounter(&t1);
    { std::lock_guard<std::mutex> lk(g_pmu); if (cg == g_clear_gen) { P.ws_ready = r; P.ws_gen++; } }
    if (logon()) { std::printf("[trainmenu] workshop painted in %.1f ms (worker)\n", double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(f.QuadPart)); std::fflush(stdout); }
}

void paint_worker()
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        std::shared_ptr<const jptskin::View> pv; std::shared_ptr<const jptskin::WsView> wv; unsigned long long cg;
        { std::unique_lock<std::mutex> lk(g_pmu); g_pcv.wait(lk, [] { return g_pending != nullptr || g_ps.ws_pending != nullptr; });
          pv = g_pending; g_pending = nullptr; wv = g_ps.ws_pending; g_ps.ws_pending = nullptr; cg = g_clear_gen; }
        const jptskin::Set* S = tm_set();
        if (!S) continue;
        if (wv) paint_ws(*S, wv, cg);   /* GHOST WORKSHOP */
        if (!pv) continue;
        const jptskin::View& v = *pv;
        const bool a = S->style_a();
        LARGE_INTEGER f, t0, t1; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
        if (a) {   /* STYLE A: the back (strips, slab, title), the list, the panel, the help bar, the guide strip */
            { const std::string k = v.key_back(); if (k != g_back_key || g_back.empty()) { g_back = jptskin::paint_back_a(*S, v); g_back_key = k; } }
            { const std::string k = "A" + v.key_left(); if (k != g_pl.key) { g_pl.pic = jptskin::paint_list_a(*S, v); g_pl.key = k; } }
            { const std::string k = "A" + v.key_right(); if (k != g_pr.key) { g_pr.pic = jptskin::paint_panel_a(*S, v); g_pr.key = k; } }
            { const std::string k = v.help; if (k != g_ph.key || g_ph.pic.px.empty()) { g_ph.pic = jptskin::paint_help_a(*S, v.help); g_ph.key = k; } }
        } else {
            { const std::string k = v.key_left(); if (k != g_pl.key) { g_pl.pic = jptskin::paint_left(*S, v); g_pl.key = k; } }
            { const std::string k = v.key_right(); if (k != g_pr.key) { g_pr.pic = jptskin::paint_right(*S, v); g_pr.key = k; } }
        }
        { const std::string k = v.key_guide(); if (k != g_pg.key) {
            g_pg.pic = jptskin::Pic();
            if (a && v.extra_keys) g_pg.pic = jptskin::paint_ws_guide(*S, guide_keys(v));   /* a ghost row's Square / Triangle / Select (the Workshop's strip) */
            if (g_pg.pic.px.empty()) g_pg.pic = jptskin::paint_guide(*S, v);
            g_pg.key = k; } }
        auto r = std::make_shared<Ready>();
        r->a = a; r->l = g_pl.pic; r->r = g_pr.pic; r->g = g_pg.pic;
        if (a) { r->back = g_back; r->h = g_ph.pic; }
        QueryPerformanceCounter(&t1);
        { std::lock_guard<std::mutex> lk(g_pmu); if (cg == g_clear_gen) { g_ready = r; g_ready_gen++; } }   /* not for windows that went meanwhile */
        if (logon()) { std::printf("[trainmenu] painted in %.1f ms (worker)\n", double(t1.QuadPart - t0.QuadPart) * 1000.0 / double(f.QuadPart)); std::fflush(stdout); }
    }
}
/* the newest finished pictures on the overlay layer (pad thread) */
void blit_ready()
{
    std::shared_ptr<const Ready> r; unsigned long long gen;
    { std::lock_guard<std::mutex> lk(g_pmu); r = g_ready; gen = g_ready_gen; }
    if (!r || !layer_free()) return;
    if (!jsp_overlay_begin(1280, 720)) return;
    auto blit = [](const jptskin::Pic& p) { if (!p.px.empty()) jsp_overlay_blit_rgba(p.x, p.y, p.w, p.h, p.px.data(), p.w * 4); };
    if (r->a) { for (const jptskin::Pic& p : r->back) blit(p); blit(r->h); }
    for (const jptskin::Pic* p : { &r->l, &r->r, &r->g }) blit(*p);
    jsp_overlay_end();
    g_blit_gen = gen; g_drawn_at = GetTickCount64();
}
/* windows gone: nothing painted for them is shown again (the next pause waits for its own paint) */
void clear_ready() { std::lock_guard<std::mutex> lk(g_pmu); g_ready = nullptr; g_pending = nullptr; g_ps.ws_ready = nullptr; g_ps.ws_pending = nullptr; g_clear_gen++; }
void draw()
{
    const jptskin::Set* S = tm_set();
    if (!S) return;
    if (!layer_free()) { g_drawn_at = GetTickCount64(); return; }   /* another user has the layer: not drawn now, tried again with the next re-blit */
    auto v = std::make_shared<const jptskin::View>(make_view(*S));
    { std::lock_guard<std::mutex> lk(g_pmu);
      if (!g_worker) { g_worker = true; std::thread(paint_worker).detach(); }
      g_pending = v; }
    g_pcv.notify_one();
    blit_ready();   /* what is ready now (the new view follows as soon as it is painted: train_menu_pad blits it on the next poll) */
}

void hide_windows(const char* why)
{
    if (jsp_ghost_menu_closed) jsp_ghost_menu_closed();   /* GT0: an unanswered consent question is a no */
    if (!g_shown) return;
    g_shown = false; clear_ready(); if (layer_free()) jsp_overlay_close();   /* another user's drawing is not ours to close (its begin() has replaced ours already) */
    if (logon()) { std::printf("[trainmenu] windows off (%s) at %llu\n", why, GetTickCount64()); std::fflush(stdout); }
}

/* put the game's hidden pause list on a row and press Cross there. The selector is written straight to the row
 * (walking there with Down presses took about a second); only if the game does not keep that, it is
 * walked with Down presses as before. */
void go(int game_row, const char* what)
{
    g_resume.until = 0;   /* a real leave: the next pause starts on the left */
    g_goal = game_row; g_final = false; g_asked = true; g_until = 0; g_next = GetTickCount64() + 40; g_sent = 0; g_tries = 0;
    if (game_row == 2 && g_owner == 1) { g_skill_mirror = true; g_skill_away = false; }   /* the Skill Table of a pause Player 2 opened */
    jsp_tr_pause_set_row(game_row);
    std::printf("[trainmenu] %s (the game's pause row %d) at %llu\n", what, game_row, GetTickCount64()); std::fflush(stdout);
}

/* ---- GHOST WORKSHOP: the pad thread's half (the view from the Model, the motion clock, the blits; design 10A.2) ----
 * Full pictures are painted on the worker only when what they show changes (10A.4); the motion is blits of those pictures and of the
 * sprites at moved positions or cut widths, every poll while something moves (at most one compose per 15 ms), so a frame costs a copy. */
constexpr double kFrame = 1000.0 / 60.0;   /* the design counts motion in 60 Hz frames */
inline double ease(double t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return 1.0 - (1.0 - t) * (1.0 - t) * (1.0 - t); }   /* ease-out cubic */
inline double frames(unsigned long long now, unsigned long long at) { return now < at ? -1.0 : double(now - at) / kFrame; }
struct WsAnim {
    int gen = -1, toast_n = -1, setup_prev = 0; bool open = false, card_mode = false;
    std::shared_ptr<const jptskin::WsView> view;           /* the newest view built (the worker paints it) */
    unsigned long long open_at = 0, cursor_at = 0, dlg_at = 0, toast_at = 0, flip_at = 0, last_compose = 0;
    int cursor_row = -2; std::string dlg_seen, toast_seen;
    double meter_from = 0, meter_to = 0; unsigned long long meter_at = 0;
    struct Sl { double from = 0, to = 0; unsigned long long at = 0; int lit = 0; unsigned long long flash_at = 0, fire_at = 0; int flash_slot = -1; bool init = false, fired = false; } sl[jgh::kSliders];
    double bp_from[3] = {}, bp_to[3] = {}, be_from[3] = {}, be_to[3] = {}; unsigned long long bar_at = 0; std::string bar_sit;
};
WsAnim g_wa;
double eased(double from, double to, unsigned long long now, unsigned long long at, double nframes)
{
    const double t = frames(now, at);
    return t < 0 ? from : from + (to - from) * ease(t / nframes);
}
double meter_now(unsigned long long now) { return eased(g_wa.meter_from, g_wa.meter_to, now, g_wa.meter_at, g_wa.meter_from == 0 && g_wa.open_at == g_wa.meter_at ? 10.0 : 8.0); }
double slider_now(const WsAnim::Sl& s, unsigned long long now) { return eased(s.from, s.to, now, s.at, 8.0); }

/* the guide strip of the Workshop (design 10A.1): what the buttons do here */
std::vector<jptskin::WsKey> ws_keys(const jgw::Model& m)
{
    using K = jptskin::WsKey;
    /* the rebuild progress (screen 3, card kind 3): Circle cancels and nothing else works there */
    if (m.screen() == jgw::kScrProgress || (m.screen() == jgw::kScrWhy && m.card().kind == 3)) return { { 1, "Cancel" } };
    if (m.screen() == jgw::kScrWhy) {
        const jgw::Model::Card& c = m.card();
        std::vector<K> k;
        if (c.kind == 2) return { { 0, jgt::tip(c.act1.empty() ? std::string("Rebuild") : c.act1, 30) }, { 1, "Cancel" } };   /* rebuild, sure?: Cross starts, any other button is a no */
        if (c.kind == 1 || c.kind == 4) return { { 0, "OK" }, { 1, "Close" } };                                             /* Coming next / the rebuild result: both close it */
        k.push_back({ 0, jgt::tip(c.act1.empty() ? std::string("OK") : c.act1, 30) });                                        /* the Why? card: Cross the first action, Square the second */
        if (!c.act2.empty()) k.push_back({ 4, jgt::tip(c.act2, 30) });
        k.push_back({ 1, "Close" });
        return k;
    }
    if (m.screen() == jgw::kScrSetup) {
        const jgw::Model::Setup s = m.setup();
        std::vector<K> k{ { 0, s.take } };
        if (!s.change.empty()) k.push_back({ 4, s.change });
        k.push_back({ 1, s.back });
        return k;
    }
    if (m.focus() == 0) return { { 2, "Page" }, { 0, "Pick" }, { 7, "Page" }, { 1, "Close" } };
    const int r = m.sel_row(), kd = m.kind(r), xk = m.row_keys(r);
    std::vector<K> k;
    if (kd == jgw::kValue) k.push_back({ 3, "Change" });
    if (kd == jgw::kAction) k.push_back({ 0, m.reset_asked() ? std::string("Yes, reset") : "Pick" });
    if (xk & jgt::kKeySquare) k.push_back({ 4, "Use suggested" });
    if (xk & jgt::kKeyTriangle) k.push_back({ 5, "Why?" });
    if ((xk & jgt::kKeySelect) && !m.reset_asked()) k.push_back({ 6, "Reset" });
    k.push_back({ 7, "Page" });
    k.push_back({ 1, "Back" });
    return k;
}
/* the view from the Model (pad thread: the Model and the glue's Host are read here only) */
std::shared_ptr<const jptskin::WsView> ws_view(jgw::Model& m)
{
    auto v = std::make_shared<jptskin::WsView>();
    jgt::Panel p; if (jsp_ghost_gt_panel2) jsp_ghost_gt_panel2(&p);
    v->name = m.ghost_name(); v->tags = jgt::tags_text(p.tags); v->level = p.level; v->level_word = jgt::level_name(p.level);
    v->portrait = m.portrait(); v->costume = m.portrait_costume(); v->practice = !m.own(); v->still = m.still_you();
    for (int c = 0; c < m.cats(); c++) v->cats.push_back(m.cat_name(c));
    v->cat = m.sel_cat(); v->focus = m.focus(); v->rtitle = m.cat_name(m.sel_cat());
    const std::vector<int> rows = m.rows_of(m.sel_cat());
    for (int r : rows) {
        jptskin::WsRow w; w.label = m.label(r); w.value = m.value(r); w.kind = m.kind(r); w.type = m.row_type(r); w.sel = r == m.sel_row() && m.focus() == 1;
        w.keys = m.row_keys(r);
        const jgw::Model::Visual vi = m.visual(r);
        w.dim = vi.dim; w.step = vi.slider_step; w.sugg = vi.suggested; w.sugg_step = vi.suggested_step; w.floor_lo = vi.floor_lo; w.floor_hi = vi.floor_hi; w.meter = vi.meter;
        v->rows.push_back(w);
    }
    { int at = 0; for (size_t i = 0; i < rows.size(); i++) if (rows[i] == m.sel_row()) at = int(i);
      static int scroll = 0; v->show_bars = m.sel_cat() == jgw::kCatSimple; const int vis = jptskin::ws_visible_rows(*v);   /* 7 rows, or 5 with the bars */
      if (at < scroll) scroll = at; if (at >= scroll + vis) scroll = at - vis + 1; if (scroll > std::max(0, int(rows.size()) - vis)) scroll = std::max(0, int(rows.size()) - vis);
      v->scroll = scroll; }
    v->show_bars = m.sel_cat() == jgw::kCatSimple;
    if (v->show_bars) { const jgw::Model::Bars b = m.bars(); v->bars.ok = b.ok; v->bars.situation = b.situation; v->bars.n = b.n;
                        for (int i = 0; i < 3; i++) { v->bars.words[i] = jgw::bar_words(b, i); v->bars.plain[i] = b.plain[i]; v->bars.edited[i] = b.edited[i]; } }
    v->help = m.focus() == 0 ? std::string("Simple: style and three sliders. Suggested: tips from your own matches.") : m.help(m.sel_row());
    v->keys = ws_keys(m);
    v->screen = m.screen() == jgw::kScrProgress ? int(jgw::kScrWhy) : m.screen();   /* the rebuild progress card (screen 3) is drawn as the Why? card: m.card() in the dialog */
    if (v->screen == jgw::kScrWhy) { const jgw::Model::Card& c = m.card(); jptskin::WsCard& w = v->card;
        w.kind = c.kind; w.title = c.title; w.from = c.from; w.big_a = c.big_a; w.big_b = c.big_b; w.label_a = c.label_a; w.label_b = c.label_b;
        w.size_a = c.size_a; w.size_b = c.size_b; w.act1 = c.act1; w.act2 = c.act2; w.pa = c.pa; w.pb = c.pb; w.bars = c.bars; w.lines = c.lines; }
    if (v->screen == jgw::kScrSetup) { const jgw::Model::Setup s = m.setup(); jptskin::WsSetup& w = v->setup;
        w.step = s.step; w.steps = s.steps; w.title = s.title; w.body = s.body; w.body2 = s.body2; w.take = s.take; w.change = s.change; w.back = s.back; }
    v->toast = m.toast_text();
    return v;
}
/* what moved: start the motion of each piece that changed (called when the Model's gen moves) */
void ws_targets(const jgw::Model& m, const jptskin::WsView& v, unsigned long long now)
{
    WsAnim& a = g_wa;
    const bool opening = m.is_open() && !a.open;
    if (opening) { a.open_at = now; a.meter_from = 0; a.meter_to = v.still; a.meter_at = now; a.cursor_at = now; for (WsAnim::Sl& s : a.sl) s.init = false; a.bar_sit.clear(); }
    a.open = m.is_open();
    if (!opening && std::fabs(v.still - a.meter_to) > 1e-6) { a.meter_from = meter_now(now); a.meter_to = v.still; a.meter_at = now; }
    const int cr = v.focus == 1 ? m.sel_row() : -1;
    if (cr != a.cursor_row) { a.cursor_row = cr; a.cursor_at = now; }
    int stagger = 0;   /* "Use suggested / preset change: all sliders animate to their new steps one row after another (2 frames apart)" */
    for (const jptskin::WsRow& r : v.rows) {
        if (r.type != jgw::R_SLIDER) continue;
        int id = -1; for (int i = 0; i < m.rows() && id < 0; i++) if (m.row_type(i) == jgw::R_SLIDER && m.label(i) == r.label) id = m.row_slider(i);
        if (id < 0 || id >= jgh::kSliders) continue;
        WsAnim::Sl& s = a.sl[id];
        if (!s.init) { s.from = s.to = r.step; s.lit = r.step; s.at = now; s.init = true; s.fired = r.sugg && r.step == r.sugg_step; continue; }
        if (std::lround(s.to) != r.step) {
            s.from = slider_now(s, now); s.to = r.step; s.at = now + (unsigned long long)(stagger * 2 * kFrame); stagger++;
            s.fired = false;
        }
    }
    if (v.show_bars && v.bars.ok) {
        const bool same = v.bars.situation == a.bar_sit;
        for (int i = 0; i < 3; i++) {
            const double cp = same ? eased(a.bp_from[i], a.bp_to[i], now, a.bar_at, 8) : 0, ce = same ? eased(a.be_from[i], a.be_to[i], now, a.bar_at, 8) : 0;
            a.bp_from[i] = same ? cp : 0; a.be_from[i] = same ? ce : 0; a.bp_to[i] = v.bars.plain[i]; a.be_to[i] = v.bars.edited[i];
        }
        a.bar_at = now; a.bar_sit = v.bars.situation;   /* a new situation grows its bars from 0; a new edit eases them */
    }
    if (a.setup_prev > 0 && m.setup_step() == 0 && m.is_open()) a.flip_at = now;   /* the guided setup's last card reveals the ghost card */
    a.setup_prev = m.setup_step();
}
/* a picture cut to its first w columns (the overlay copies rows with the picture's own stride) */
void blit_cut(const jptskin::Pic& p, int x, int y, int w)
{
    if (p.px.empty() || w <= 0) return;
    jsp_overlay_blit_rgba(x, y, std::min(w, p.w), p.h, p.px.data(), p.w * 4);
}
void blit_at(const jptskin::Pic& p, int x, int y) { if (!p.px.empty()) jsp_overlay_blit_rgba(x, y, p.w, p.h, p.px.data(), p.w * 4); }
/* one frame; true while something still moves */
bool ws_compose(unsigned long long now)
{
    std::shared_ptr<const WsReady> rp; std::shared_ptr<const Ready> menu;
    { std::lock_guard<std::mutex> lk(g_pmu); rp = g_ps.ws_ready; menu = g_ready; }
    if (!rp || !rp->spr || !layer_free()) return rp == nullptr;   /* not painted yet: try again next poll */
    const WsReady& r = *rp; const jptskin::WsGeom& G = r.geom; const jptskin::WsSprites& sp = *r.spr; const jptskin::WsView& v = *r.view;
    WsAnim& a = g_wa;
    bool moving = false;
    /* the dialog and the toast start moving when their pictures are there */
    if (!r.dlg_key.empty() && r.dlg_key != a.dlg_seen) { a.dlg_seen = r.dlg_key; a.dlg_at = now; }
    if (r.dlg_key.empty()) a.dlg_seen.clear();
    if (!r.toast_text.empty() && r.toast_text != a.toast_seen && a.toast_at == 1) { a.toast_seen = r.toast_text; a.toast_at = now; }
    if (!jsp_overlay_begin(1280, 720)) return true;
    if (a.open) {
        const double fo = frames(now, a.open_at);
        const double strip = ease(fo / 8.0), slide = ease(fo / 6.0);
        moving |= fo < 10;
        for (const jptskin::Pic& p : r.back) blit_at(p, p.x, p.y + int((p.y < 360 ? -(p.y + p.h) : (720 - p.y)) * (1.0 - strip)));   /* comic strips slide in */
        /* the ghost card: slides from the left on open; flips (scale X 1 -> 0 -> 1) when the setup finished */
        const double ff = frames(now, a.flip_at);
        int cx = r.card.x - int((r.card.x + r.card.w) * (1.0 - slide));
        if (a.flip_at && ff >= 0 && ff < 10) { moving = true; const jptskin::Pic f = jptskin::scale_pic_x(r.card, float(std::fabs(std::cos(3.14159265 * ff / 10.0)))); blit_at(f, f.x, f.y); }
        else blit_at(r.card, cx, r.card.y);
        /* Original play: the meter fills from 0 when the Workshop opens, then eases to each new value */
        const double mv = meter_now(now); moving |= std::fabs(mv - a.meter_to) > 0.002;
        blit_at(sp.meter_track, G.meter.x + (cx - r.card.x), G.meter.y);
        blit_cut(sp.meter_fill, G.meter.x + (cx - r.card.x), G.meter.y, int(G.meter.w * std::clamp(mv, 0.0, 1.0) + 0.5));
        blit_at(r.panel, r.panel.x, r.panel.y);
        /* the cursor sweep grows left to right (6 frames) */
        for (size_t k = 0; k < G.row.size(); k++) {
            const int i = v.scroll + int(k);
            if (i >= int(v.rows.size())) break;
            const jptskin::WsRow& row = v.rows[size_t(i)];
            if (row.sel) { const double fc = frames(now, a.cursor_at); moving |= fc < 6; blit_cut(sp.cursor, G.row[k].x, G.row[k].y, int(G.row[k].w * ease(fc / 6.0) + 0.5));
                          blit_at(r.sel, r.sel.x, r.sel.y); }   /* its words again, over the sweep */
            /* a slider's chevrons: eased, one lit after another; a flash on the newest; a flame when it reaches the suggested step */
            if (row.type != jgw::R_SLIDER || k >= G.slot.size() || G.slot[k].size() < 7) continue;
            int id = -1; for (int s = 0; s < jgh::kSliders && id < 0; s++) if (g_wa.sl[s].init && jgw::slider_label(s) == row.label) id = s;
            WsAnim::Sl* s = id >= 0 ? &a.sl[id] : nullptr;
            const double shown = s ? slider_now(*s, now) : row.step;
            const int lit = int(std::lround(shown));
            if (s) {
                moving |= std::fabs(shown - s->to) > 0.01;
                if (lit != s->lit) { s->flash_slot = 3 + (std::abs(lit) > std::abs(s->lit) ? lit : s->lit); s->lit = lit; s->flash_at = now; }
                if (!s->fired && row.sugg && lit == row.sugg_step && std::fabs(shown - s->to) < 0.01 && s->to == row.sugg_step && row.sugg_step != 0) { s->fired = true; s->fire_at = now; }
            }
            for (int q = 0; q < 7; q++) {   /* lit / unlit per slot (lane 5b's rule), then the hollow suggested step over its slot */
                const jptskin::WsRect& R = G.slot[k][size_t(q)];
                blit_at(jptskin::ws_slot_lit(lit, q) ? sp.chev_on[q] : sp.chev_off[q], R.x, R.y);
            }
            if (row.sugg) { const int q = jptskin::ws_slot_of(row.sugg_step); if (!jptskin::ws_slot_lit(lit, q)) { const jptskin::WsRect& R = G.slot[k][size_t(q)]; blit_at(sp.chev_sugg[q], R.x, R.y); } }
            if (s && s->flash_slot >= 0 && s->flash_slot < 7) { const double fl = frames(now, s->flash_at); if (fl >= 0 && fl < 3) { moving = true; const jptskin::WsRect& R = G.slot[k][size_t(s->flash_slot)]; const jptskin::Pic& f = sp.flash[std::min(2, int(fl))]; blit_at(f, R.x + (R.w - f.w) / 2, R.y + (R.h - f.h) / 2); } }
            if (s && s->fire_at) { const double fl = frames(now, s->fire_at); if (fl >= 0 && fl < 6) { moving = true; const jptskin::WsRect& R = G.slot[k][size_t(jptskin::ws_slot_of(row.sugg_step))]; const jptskin::Pic& f = sp.fire[std::min(2, int(fl / 2))]; blit_at(f, R.x + (R.w - f.w) / 2, R.y + R.h - f.h); } }
        }
        /* "Preview": both fills are full-height sprites, so plain goes first and edited on top; they ease over 8 frames */
        if (v.show_bars && v.bars.ok) for (int i = 0; i < v.bars.n && i < 3; i++) {
            const jptskin::WsRect& B = G.bar[i];
            const double pp = eased(a.bp_from[i], a.bp_to[i], now, a.bar_at, 8), pe = eased(a.be_from[i], a.be_to[i], now, a.bar_at, 8);
            moving |= frames(now, a.bar_at) < 8;
            blit_at(sp.bar_track, B.x, B.y);
            blit_cut(sp.bar_plain, B.x, B.y, int(B.w * std::clamp(pp, 0.0, 1.0) + 0.5));
            blit_cut(sp.bar_edit, B.x, B.y, int(B.w * std::clamp(pe, 0.0, 1.0) + 0.5));
        }
        blit_at(r.help, r.help.x, r.help.y);
        blit_at(r.guide, r.guide.x, r.guide.y);
    } else if (menu) {   /* a Why? card from an after-match Advice row: the Training menu under it */
        if (menu->a) { for (const jptskin::Pic& p : menu->back) blit_at(p, p.x, p.y); blit_at(menu->h, menu->h.x, menu->h.y); }
        blit_at(menu->l, menu->l.x, menu->l.y); blit_at(menu->r, menu->r.x, menu->r.y);
        if (v.screen != 0) blit_at(r.guide, r.guide.x, r.guide.y); else blit_at(menu->g, menu->g.x, menu->g.y);
    }
    /* the dialog: scales in (the game's Free Battle box does, 6 frames), its two big numbers count up (10 frames) */
    if (v.screen != 0 && !r.dialog.empty()) {
        const double fd = frames(now, a.dlg_at);
        const int nin = int(r.dialog_in.size());
        if (fd >= 0 && fd < nin * 1.5 && nin) { const jptskin::Pic& p = r.dialog_in[size_t(std::min(nin - 1, int(fd / 1.5)))]; blit_at(p, p.x, p.y); moving = true; }
        else { const int ci = std::min(int(r.dialog.size()) - 1, int(std::max(0.0, fd - nin * 1.5) / 10.0 * double(r.dialog.size() - 1) + 0.5));
               const jptskin::Pic& p = r.dialog[size_t(ci)]; blit_at(p, p.x, p.y); moving |= ci < int(r.dialog.size()) - 1; }
    }
    /* the toast: slides down (4 frames), stays 2 s */
    if (!r.toast.px.empty() && a.toast_at > 1) {
        const double ft = frames(now, a.toast_at);
        if (ft >= 0 && ft * kFrame < 2000.0) { moving = true; blit_at(r.toast, r.toast.x, r.toast.y - int((r.toast.y + r.toast.h) * (1.0 - ease(ft / 4.0)))); }
    }
    jsp_overlay_end();
    a.last_compose = now; g_drawn_at = now;
    return moving;
}
/* the Model may be active: build its view when it changed, run the motion. Returns true when the Workshop owns the screen this poll. */
bool ws_poll(jgw::Model* m, unsigned long long now, bool force)
{
    const jptskin::Set* S = tm_set();
    if (!m || !S) return false;
    const int tn = m->toast_serial();
    if (tn != g_wa.toast_n) { const bool first = g_wa.toast_n < 0; g_wa.toast_n = tn; if (!first) { g_wa.toast_at = 1; g_wa.toast_seen.clear(); } }   /* 1: waiting for its picture */
    if (!m->active()) {
        if (g_wa.open || g_wa.card_mode) { g_wa.open = false; g_wa.card_mode = false; g_wa.gen = -1; force = true; }
        /* a toast from an after-match Advice row (Cross applied a ghost setting): shown over the menu */
        if (g_wa.toast_at == 1 || (g_wa.toast_at > 1 && frames(now, g_wa.toast_at) * kFrame < 2100.0)) {
            if (m->gen() != g_wa.gen) { g_wa.gen = m->gen(); g_wa.view = ws_view(*m); { std::lock_guard<std::mutex> lk(g_pmu); g_ps.ws_pending = g_wa.view; } g_pcv.notify_one(); }
            if (now - g_wa.last_compose >= 15) ws_compose(now);
            return true;
        }
        return false;
    }
    if (!jptskin::ws_ok(*S)) { std::printf("[trainmenu] Ghost Workshop: the game's Style A art is not all there; closed\n"); std::fflush(stdout); m->close(); return false; }
    g_wa.card_mode = !m->is_open();
    bool lost; { std::lock_guard<std::mutex> lk(g_pmu); lost = !g_ps.ws_ready && !g_ps.ws_pending; }   /* the windows went and came back: paint again */
    if (m->gen() != g_wa.gen || force || lost) {
        g_wa.gen = m->gen();
        g_wa.view = ws_view(*m);
        ws_targets(*m, *g_wa.view, now);
        { std::lock_guard<std::mutex> lk(g_pmu); if (!g_worker) { g_worker = true; std::thread(paint_worker).detach(); } g_ps.ws_pending = g_wa.view; }
        g_pcv.notify_one();
    }
    static bool moving = true; static unsigned long long seen_gen = 0;
    unsigned long long wg; { std::lock_guard<std::mutex> lk(g_pmu); wg = g_ps.ws_gen; }
    if (force || wg != seen_gen || (moving && now - g_wa.last_compose >= 15) || now - g_wa.last_compose >= kReblitMs) { seen_gen = wg; moving = ws_compose(now); }
    return true;
}
/* the pad: one press a poll, in the Workshop's own buttons (menu buttons, never the fight key config: design 10) */
jgw::Key ws_key(uint16_t pressed)
{
    static const struct { uint16_t b; jgw::Key k; } map[] = { { B_UP, jgw::kUp }, { B_DOWN, jgw::kDown }, { B_LEFT, jgw::kLeft }, { B_RIGHT, jgw::kRight },
        { B_CROSS, jgw::kCross }, { B_CIRCLE, jgw::kCircle }, { B_START, jgw::kStart }, { B_SQUARE, jgw::kSquare }, { B_TRIANGLE, jgw::kTriangle },
        { B_SELECT, jgw::kSelect }, { B_L1, jgw::kL1 }, { B_R1, jgw::kR1 } };
    for (const auto& e : map) if (pressed & e.b) return e.k;
    return jgw::Key(0);
}
}

/* 1: the two-window menu replaces the pause menu's Training settings row. 0 in a rollback run (the game's pause menu keeps its own Training
 * settings row), with TRAIN_MENU=0, and when the player's disc copy did not give every piece of the game's art (never a drawn stand-in). */
int train_menu_on(void)
{
    if (!enabled() || jsp_tr_session()) return 0;
    jsp_train_art_start();
    return g_tm_art.load(std::memory_order_acquire) == 3 ? 0 : 1;
}

/* render thread: is this HUD draw the game's pause panel? (720p: x 432..848, y 192..528; the box is in -1..1, y up)
 * ASSUMPTION: the panel is told from other HUD draws only by that box, measured on screenshots at 1280 x 720. */
int train_menu_hide(const float* box)
{
    if (!g_cover) return 0;
    /* STYLE A (menu-a): the dark strip at y ~490 (x 445-835) that showed through the glass panels: a thin draw of the game's pause screen
     * whose quad reaches outside the box. The wide rule (TRAIN_MENU_HIDE_WIDE, default on) also hides thin draws centred in the box
     * (jsp_train_skin.h pause_hide). TRAIN_MENU_STRIP_LOG=1 logs (at most 60 per pause) every HUD draw over the panel's place that is
     * still drawn, so one run tells what is left. */
    static const bool wide = envi("TRAIN_MENU_HIDE_WIDE", 1) != 0, slog = envi("TRAIN_MENU_STRIP_LOG", 0) == 1;
    const int h = jptskin::pause_hide(box, wide);
    if (slog) {
        static int n = 0; static unsigned long long last = 0;
        const unsigned long long now = GetTickCount64();
        if (now - last > 3000) n = 0;   /* a new pause */
        last = now;
        if (n < 60 && (h == 2 || (!h && box[2] > -0.36f && box[0] < 0.36f && box[3] > -0.52f && box[1] < 0.52f))) {
            n++; std::printf("[trainmenu] strip: %s box x %.3f..%.3f y %.3f..%.3f\n", h == 2 ? "hidden by the wide rule" : "drawn", box[0], box[2], box[1], box[3]); std::fflush(stdout); }
    }
    return h ? 1 : 0;
}

/* jsp_game.cpp game_pad_filter, before everything else of Training: 1 = the pad read is ours */
int train_menu_pad(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (!enabled()) return 0;
    /* an online session or a re-run tick: the menu does nothing (it presses buttons for the game from the host's clock);
     * windows that are up go, the pad is the game's */
    if (jsp_tr_session()) { if (port == 0 && (g_shown || g_cover)) { hide_windows("an online session"); g_cover = false; g_goal = 0; g_sent = 0; g_owner = 0; g_owner_known = false; g_skill_mirror = false; } return 0; }
    /* the game's art not (yet) there: the pad is the game's and its own pause menu shows (with its Training settings row when the art
     * could not be read: train_menu_on 0). Read on a background thread from the main menu on; started here too (MENU_PAGES=0). */
    if (!tm_set()) { if (jsp_tr_active()) jsp_train_art_start(); return 0; }
    int depth = 0, row = 0;
    bool list_up = jsp_tr_active() && jsp_tr_pause_info(&depth, &row) && depth == 0;
    {   /* FIX (gt0 run g15): after the Results the list is the game's after-match list (View Replay on its row 3): left as the game's own */
        const bool fight = jsp_tr_fight() != 0;
        if (port == 0) g_after.tick(jsp_fight_end_state ? jsp_fight_end_state() : -1, fight);
        const bool after = list_up && g_after.list(fight);
        if (after) list_up = false;
        if (port == 0 && after != g_after_said) { g_after_said = after;
            if (after) { std::printf("[trainmenu] the game's after-match list is up: its own rows, no Training windows\n"); std::fflush(stdout); } }
    }
    const unsigned long long now = GetTickCount64();
    if (port < 2) {   /* whose Start came last, and Player 1's pad for the passing on */
        if ((*b & B_START) && !(g_start_prev[port] & B_START)) g_start_ms[port] = now;
        g_start_prev[port] = *b;
        if (port == 0) { g_p1_b = *b; g_p1_lx = *lx; g_p1_ly = *ly; }
    }
    if (g_skill_mirror && port == 0) {   /* over when the list is back after having been away, or after two minutes */
        static unsigned long long since = 0;
        if (!g_skill_away) since = now;
        if (!list_up) g_skill_away = true;
        else if (g_skill_away) { g_skill_mirror = false; g_skill_away = false; }
        if (g_skill_mirror && now - since > 120000) { g_skill_mirror = false; g_skill_away = false; }
    }
    if (!list_up) {
        if (port == 1 && g_owner == 1 && jsp_tr_active()) {
            /* one of the game's own screens of a pause that Player 2 opened: Player 1 answers it too */
            int d4 = 0, r4 = 0;
            if (g_skill_mirror || (jsp_tr_pause_info(&d4, &r4) && d4 >= 1)) {
                *b |= g_p1_b;
                if (g_p1_lx < 64 || g_p1_lx > 192) *lx = g_p1_lx;
                if (g_p1_ly < 64 || g_p1_ly > 192) *ly = g_p1_ly;
            }
        }
        if (port == 0) {
            /* The game plays its list out before its Yes / No box or the Skill table is up: for a few frames the old pause
             * list was drawn again. Our windows
             * and the cover stay for TRAIN_MENU_LEAVE_MS (default 280) after the list is left. */
            static const unsigned long long leave_ms = (unsigned long long)envi("TRAIN_MENU_LEAVE_MS", 280);
            if (g_shown || g_cover) {
                if (!g_left_at) { g_left_at = now;
                    if (logon()) { int d2 = -1, r2 = -1; const int up2 = jsp_tr_pause_info(&d2, &r2); std::printf("[trainmenu] the list is left (pause %d depth %d) at %llu\n", up2, d2, now); std::fflush(stdout); } }
                int d3 = 0, r3 = 0;
                const bool pause_gone = !jsp_tr_pause_info(&d3, &r3);   /* the Skill table (or the fight again): nothing of the list is drawn any more */
                /* FIX (GTUI in-game run 2026-11-29): with the windows up and no row asked of the game, the pause info can read "no pause" for
                 * one poll and then the list again. That blink took the windows down (the next poll put them up with the focus back on the
                 * left) and let that poll's press through to the hidden list (a Down moved it to "Skill table"; the next Circle closed the
                 * pause). Now "no pause" counts only when it lasts TRAIN_MENU_BLINK_MS (default 150) or when the menu asked the game for a
                 * row, and the presses of those polls stay ours. */
                /* FIX (gt0 run g4): on a loaded PC the blink outlasts 150 ms after almost every press; default 1000 ms now, and a re-show
                 * soon after keeps the focus window (g_resume, jsp_train_skin.h Resume) */
                static const unsigned long long blink_ms = (unsigned long long)envi("TRAIN_MENU_BLINK_MS", 1000);
                static const unsigned long long keep_ms = (unsigned long long)envi("TRAIN_MENU_KEEP_MS", 3000);
                if (!pause_gone) g_gone_since = 0; else if (!g_gone_since) g_gone_since = now;
                const bool gone = pause_gone && (g_asked || now - g_gone_since >= blink_ms);
                if (pause_gone && !gone && g_shown) { *b = 0; *lx = 128; *ly = 128; return 1; }   /* a blink: the windows stay, the press is not the game's */
                if (gone || (!pause_gone && now - g_left_at >= leave_ms)) {
                    if (g_shown) g_resume.lost(now, g_asked || g_goal || g_sent, g_focus, keep_ms);
                    hide_windows("the pause list is not up"); g_cover = false; g_left_at = 0; g_gone_since = 0; }
            }
            g_goal = 0; g_sent = 0; g_prev = 0xFFFF;
            { int d5 = 0, r5 = 0; if (!g_skill_mirror && !jsp_tr_pause_info(&d5, &r5)) { g_owner = 0; g_owner_known = false; } }   /* the fight goes on: no pause, nobody's */
            if (g_reset_after_close && !jsp_tr_pause_info(&depth, &row)) { train_opt_reset(g_reset_after_close); g_reset_after_close = 0; }
        }
        return 0;
    }
    g_left_at = 0; g_gone_since = 0;
    if (port == 0 && !g_goal && !g_sent) g_asked = false;   /* the list is up and no row of the game's is pending */
    if (port != 0) {   /* the main pad drives the menu; what it sends to the game also goes out on Player 2's pad when the pause is Player 2's */
        *b = (port == 1 && g_owner == 1 && now < g_until) ? g_btn : (uint16_t)0; *lx = 128; *ly = 128; return 1; }
    uint16_t cur = *b;
    if (*ly < 64) cur |= B_UP; else if (*ly > 192) cur |= B_DOWN;
    if (*lx < 64) cur |= B_LEFT; else if (*lx > 192) cur |= B_RIGHT;
    *b = 0; *lx = 128; *ly = 128;

    if (g_sent) {   /* the Cross went to the game: its screen comes (or the menu closes); after 1.5 s without either, ours again */
        if (now - g_sent < 1500) return 1;
        g_sent = 0;
    }
    if (g_goal) {   /* walking the hidden selector: 70 ms presses, 190 ms apart */
        if (now < g_until) { *b = g_btn; return 1; }
        /* after the Cross our windows and the cover stay as they are until the game has left its list (its Yes / No box
         * or the Skill table is up, or the menu has closed): the old pause menu showed for a moment in between */
        if (g_final) { g_goal = 0; g_final = false; g_sent = now; return 1; }
        if (now >= g_next) {
            if (row != g_goal && g_tries < 3) { g_tries++; jsp_tr_pause_set_row(g_goal); g_next = now + 40; return 1; }
            g_btn = row == g_goal ? (uint16_t)B_CROSS : (uint16_t)B_DOWN;
            g_final = row == g_goal;
            g_until = now + 70; g_next = now + 190; *b = g_btn;
        }
        return 1;
    }
    if (!g_shown) { if (jsp_ghost_menu_opened) jsp_ghost_menu_opened(row);   /* GT0: the game's No to a Restart asked by a ghost row */
        { static int shown_match = -1; const int gm = jsp_ghost_menu_match ? jsp_ghost_menu_match() : 0;   /* GT0: a ghost match began or ended: */
          if (gm != shown_match) { if (shown_match >= 0) { g_cat = 0; g_row = 0; g_scroll = 0; } shown_match = gm; } }   /* its first category */
        g_shown = true; g_cover = true; g_focus = g_resume.show(now); g_prev = 0xFFFF;
        first_open_ghost();   /* GT1: the first pause of the session in Training opens on the "Fight <alias>" row */
        draw();
        if (!g_owner_known) { g_owner_known = true; g_owner = (g_start_ms[1] > g_start_ms[0] && now - g_start_ms[1] < 3000) ? 1 : 0; }
        if (g_owner == 1) { std::printf("[trainmenu] this pause was opened by Player 2's pad: the game's rows are answered on it\n"); std::fflush(stdout); }
        if (logon()) { std::printf("[trainmenu] windows on (pause row %d) at %llu\n", row, now); std::fflush(stdout); } }
    if (g_prev == 0xFFFF) { if (cur & (B_START | B_CROSS | B_CIRCLE)) return 1; g_prev = 0; }   /* the press that opened the pause menu is let go first */
    uint16_t pressed = (uint16_t)(cur & ~g_prev); g_prev = cur;
    const int dir = (cur & B_UP) ? 1 : (cur & B_DOWN) ? 2 : (cur & B_LEFT) ? 3 : (cur & B_RIGHT) ? 4 : 0;   /* a held direction repeats */
    if (dir && dir == g_hold_dir) { if (++g_hold > 24 && (g_hold % 8) == 0) pressed |= dir == 1 ? B_UP : dir == 2 ? B_DOWN : dir == 3 ? B_LEFT : B_RIGHT; }
    else { g_hold_dir = dir; g_hold = 0; }
    /* GHOST CREATIVE CONTROL: while the Model is active (the Workshop, or a Why? card from an Advice row) it has the pad and the screen */
    if (jgw::Model* ws = jsp_ghost_ws ? jsp_ghost_ws() : nullptr) {
        const bool was = ws->active();
        if (was && pressed) {
            if (const jgw::Key k = ws_key(pressed)) {
                ws->press(k);
                const int gr = jsp_ghost_menu_go ? jsp_ghost_menu_go() : 0;   /* a drill or a restart asked of the game (the glue's request) */
                if (gr >= 1 && gr <= 5) { g_wa = WsAnim(); go(gr, "Ghost Workshop"); hide_windows("the Ghost Workshop asked the game"); return 1; }
            }
            pressed = 0;
        }
        if (ws_poll(ws, now, false) && (was || !pressed)) return 1;   /* a toast over the menu: a press goes on to the menu (it then redraws) */
        if (was) { g_wa.gen = -1; draw(); return 1; }   /* the Workshop closed: the Ghost category again */
    }
    if (!pressed) {   /* a newly painted view (the worker), or the cached pictures again (another user may have had the layer) */
        bool fresh; { std::lock_guard<std::mutex> lk(g_pmu); fresh = g_ready_gen != g_blit_gen; }
        if (fresh) blit_ready(); else if (now - g_drawn_at >= kReblitMs) draw();
        return 1; }   /* the cached pictures again (another user may have had the layer) */
    const std::vector<Cat>& cs = cats();
    if (g_cat >= (int)cs.size()) { g_cat = 0; g_row = 0; g_scroll = 0; }   /* GT0: the model can be built again (a ghost match began or ended) */
    const Cat& cat = cs[(size_t)g_cat];
    if (g_focus == 1 && g_row >= (int)cat.opts.size()) { g_focus = 0; g_row = 0; g_scroll = 0; }
    bool redraw = false;
    if (g_focus == 0) {
        if (pressed & (B_CIRCLE | B_START)) { go(1, "close"); hide_windows("closing"); return 1; }
        if (pressed & B_UP) { g_cat = (g_cat + (int)cs.size() - 1) % (int)cs.size(); g_row = 0; g_scroll = 0; redraw = true; }
        else if (pressed & B_DOWN) { g_cat = (g_cat + 1) % (int)cs.size(); g_row = 0; g_scroll = 0; redraw = true; }
        else if (pressed & (B_CROSS | B_RIGHT)) {
            if (cat.game_row) { if (pressed & B_CROSS) { go(cat.game_row, cat.name.c_str()); return 1; } }
            else { g_focus = 1; g_row = 0; g_scroll = 0; redraw = true; }
        }
    } else {
        const int n = (int)cat.opts.size();
        const Opt& o = cat.opts[(size_t)g_row];
        if (pressed & B_START) { go(1, "close"); hide_windows("closing"); return 1; }
        if (pressed & B_CIRCLE) { g_focus = 0; redraw = true; }
        else if (pressed & B_UP) { g_row = (g_row + n - 1) % n; redraw = true; }
        else if (pressed & B_DOWN) { g_row = (g_row + 1) % n; redraw = true; }
        else if (o.kind == K_GHOST) {   /* GT0: value rows change, action rows act on Cross, read-only and locked rows do nothing */
            const int gi = o.id - V_GHOST0, gk = jsp_ghost_menu_kind ? jsp_ghost_menu_kind(gi) : 0;
            const bool act = gk == 1 ? (pressed & B_CROSS) != 0 : gk == 0 ? (pressed & (B_LEFT | B_RIGHT | B_CROSS)) != 0 : false;
            /* CREATIVE CONTROL: a row's extra buttons (Advice: Triangle Why?, Square the ghost part; Style: Square use suggested) */
            const int xk = jsp_ghost_menu_keys ? jsp_ghost_menu_keys(gi) : 0;
            const int xd = (pressed & B_TRIANGLE) && (xk & jgt::kKeyTriangle) ? jgw::kTriangle : (pressed & B_SQUARE) && (xk & jgt::kKeySquare) ? jgw::kSquare
                         : (pressed & B_SELECT) && (xk & jgt::kKeySelect) ? jgw::kSelect : 0;
            if (xd && !act) {
                change(o, xd); redraw = true;
                if (jgw::Model* ws = jsp_ghost_ws ? jsp_ghost_ws() : nullptr) if (ws_poll(ws, now, true)) return 1;   /* a Why? card or a toast */
            }
            if (act) {
                change(o, (pressed & B_LEFT) ? -1 : (pressed & B_CROSS) ? 2 : 1); redraw = true;   /* 2 = Cross */
                if (jgw::Model* ws = jsp_ghost_ws ? jsp_ghost_ws() : nullptr) if (ws->active()) { g_wa.gen = -1; ws_poll(ws, now, true); return 1; }   /* My Ghost... opened it */
                const int gr = jsp_ghost_menu_go ? jsp_ghost_menu_go() : 0;
                if (gr >= 1 && gr <= 5) { go(gr, o.label.c_str()); hide_windows("a ghost row asked the game"); return 1; }
            }
        }
        else if (o.kind == K_ACTION) {
            if (pressed & B_CROSS) {   /* a position reset: the menu closes and the fighters are placed as the fight goes on */
                if (o.id == V_RESET_SAVED && !train_opt_saved()) return 1;   /* nothing saved yet: the row says so */
                g_reset_after_close = o.id == V_RESET_START ? 1 : o.id == V_RESET_CLOSE ? 2 : o.id == V_CALL ? 3 : o.id == V_RESET_SAVED ? 4 : 5;
                go(1, o.label.c_str()); hide_windows("closing"); return 1;
            }
        }
        else if (pressed & (B_LEFT | B_RIGHT | B_CROSS)) { change(o, (pressed & B_LEFT) ? -1 : 1); redraw = true; }
    }
    if (redraw) draw();
    return 1;
}
#endif  // JSP_US_CODE
