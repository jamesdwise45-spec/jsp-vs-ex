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

enum { B_SELECT = 0x0001, B_START = 0x0008, B_UP = 0x0010, B_RIGHT = 0x0020, B_DOWN = 0x0040, B_LEFT = 0x0080, B_CIRCLE = 0x2000, B_CROSS = 0x4000 };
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
};
PaintShared& g_ps = *new PaintShared;   // never freed (see above)
Cached &g_pl = g_ps.pl, &g_pr = g_ps.pr, &g_pg = g_ps.pg, &g_ph = g_ps.ph;
std::vector<jptskin::Pic>& g_back = g_ps.back; std::string& g_back_key = g_ps.back_key;
std::mutex& g_pmu = g_ps.mu; std::condition_variable& g_pcv = g_ps.cv;
std::shared_ptr<const jptskin::View>& g_pending = g_ps.pending;
std::shared_ptr<const Ready>& g_ready = g_ps.ready;
unsigned long long g_ready_gen = 0, g_blit_gen = 0, g_clear_gen = 0;
bool g_worker = false;
void paint_worker()
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    for (;;) {
        std::shared_ptr<const jptskin::View> pv; unsigned long long cg;
        { std::unique_lock<std::mutex> lk(g_pmu); g_pcv.wait(lk, [] { return g_pending != nullptr; }); pv = g_pending; g_pending = nullptr; cg = g_clear_gen; }
        const jptskin::Set* S = tm_set();
        if (!S) continue;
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
        { const std::string k = v.key_guide(); if (k != g_pg.key) { g_pg.pic = jptskin::paint_guide(*S, v); g_pg.key = k; } }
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
void clear_ready() { std::lock_guard<std::mutex> lk(g_pmu); g_ready = nullptr; g_pending = nullptr; g_clear_gen++; }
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
            if (act) {
                change(o, (pressed & B_LEFT) ? -1 : (pressed & B_CROSS) ? 2 : 1); redraw = true;   /* 2 = Cross */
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
