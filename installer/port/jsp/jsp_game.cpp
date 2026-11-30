#include <set>
#include <map>
/*
 * jsp_game.cpp -- the J-Stars game code of the v0.15 port (jstars_game.cpp), on the v0.19 toolkit.
 *
 * PC wording of the save/install messages, Exit Game in Options, the port's screen tracking, arrow keys and mouse
 * in the menus, the HUD size and edge smoothing choices, the FPS counter, Training mode and the research modes
 * behind it. It uses the title-port hooks of the toolkit patches 0500 (indirect calls), 6500/6501 (pad), 2508 (the
 * Yes/No box), 2507 (texture patch) and 2509 (frame pictures).
 *
 * v0.19 note: the cellGame install overrides below are not registered; the v0.19 installer installs the game data
 * and jsp_hle.cpp holds cellGameDataCheck for file streaming. The v0.15 notes on them follow.
 *
 * jstars_game.cpp -- cellGame game-data install handshake for the J-Stars port.
 *
 * J-Stars installs data to /dev_hdd0/game/BLUS31519-INSTALL on first boot.
 * The firmware handshake is:
 *
 *   cellGameDataCheck(GAMEDATA, dir)  -> CELL_GAME_RET_NONE   (no data yet)
 *   cellGameCreateGameData(init, ...) -> temp content/USRDIR paths
 *   ... the title writes its files ...
 *   cellGameContentPermit(...)        -> data becomes real, PARAM.SFO written
 *
 * and a directory only counts as game data once it holds a PARAM.SFO.
 *
 * The runtime's libs/system/cellGame.c differs in two ways that together
 * produced BROKEN_EXIT_GAMEDATA: ContentPermit creates the game-data
 * directories even when the check found nothing and nothing was created, and
 * DataCheck treats any existing directory as installed data. So the first
 * boot left an empty BLUS31519-INSTALL behind, and every later boot found
 * "data" with nothing in it.
 *
 * These overrides wrap the runtime's functions (which keep the check-session
 * state ContentPermit relies on) and fix just those two points, plus write a
 * PARAM.SFO from the title's CellGameSetInitParams in CreateGameData so the
 * installed data is recognised on the next boot.
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <mutex>
#include <unordered_map>
#include <cstring>
#include <string>
#include <thread>
#include <vector>
#include "jsp_session_reader.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>        /* GetTickCount64 */
#include <tlhelp32.h>       /* SIX_WATCH: the game's threads */

#include "ps3emu/error_codes.h"
#include "ppu_recomp.h"     /* ppu_context, vm_base */
#include "jsp_region.h"
#include "jsp_lod_lifetime.h"
#include "jsp_discord.h"   /* ENHANCEMENT (Discord Rich Presence): jsp_game_presence */
#include "jsp_overlay_api.h"   /* the port overlay (toolkit patch 2517): the Training readout */
#include "jsp_train_readout.h"
#include "jsp_feature_gate.h"   /* FIX (merge of main): when the feature files stay away from rollback (jsp_session_on, jsp_model_viewer_allowed) */

extern "C" void ps3_hle_register_ctx(uint32_t nid, const char* name,
                                     void (*fn)(ppu_context*));
/* Runtime implementations; their pointer parameters are guest EAs. */
extern "C" int32_t cellGameDataCheck(uint32_t type, const char* dirName, void* size);
extern "C" int32_t cellGameContentPermit(char* contentInfoPath, char* usrdirPath);
extern "C" int32_t cellGameCreateGameData(void* init, char* tmp_contentInfoPath, char* tmp_usrdirPath);
extern "C" volatile unsigned long long g_ppu_fs_last_read_ms;   /* ppu_fs.cpp: last cellFsRead */
extern "C" int jsp_port_menu_overlay_held(void);   /* jsp_port_menu.cpp: 1 while its page, version line or join prompt holds the overlay */
extern "C" int jsp_net_overlay_held(void);         /* jsp_net_game.cpp: 1 while the rollback message line or a status badge holds the overlay */
extern "C" int jsp_net_boot_lobby(void);           /* jsp_net_game.cpp: 1 = the lobby start (JSP_ROLLBACK=1 with no role key: native rooms pair the players) */
extern "C" int jsp_stepper_in_replay(void);        /* jsp_stepper.cpp: 1 while the rollback core runs ticks again after a rollback */
extern "C" void (*g_spu_put_hook_img)(int image_id, uint32_t ea, uint32_t size);   /* spu_channels.c */
extern "C" void (*g_cellpad_filter)(uint32_t port_no, uint16_t* buttons, uint16_t* lx, uint16_t* ly);   /* cellPad.c */
extern "C" void (*g_cellpad_rstick_filter)(uint32_t port_no, uint16_t* rx, uint16_t* ry);   /* cellPad.c */
extern "C" int g_cellpad_want_p2;   /* cellPad.c */
extern "C" { int g_jstars_fb_rows = 2; }   /* rows in the Free Battle list, read by func_001E6E98 (hand edit in ppu_recomp_010.cpp) */
extern "C" void (*g_tex_patch_hook)(uint32_t off, uint32_t w, uint32_t h, uint32_t fmt);   /* rsx_d3d12_backend.c */
extern "C" int (*g_rsx_tint_rects)(short (*rects)[4], float (*rgb)[3], int max);   /* rsx_d3d12_backend.c, toolkit 2920 */
extern "C" int (*g_pad_arrows_dpad)(void);   /* cellPad.c */
extern "C" int (*g_pad_mouse_look)(void);    /* cellPad.c, INPUT_MODE=kbm */
extern "C" int (*g_pad_mouse_menus)(void);   /* cellPad.c, INPUT_MODE=kbm */
extern "C" float (*g_rsx_ui_scale)(uint32_t rt_off, const float* box, float* ax, float* ay);   /* rsx_d3d12_backend.c */
extern "C" int (*g_rsx_aa_mode)(uint32_t rt_off);   /* rsx_d3d12_backend.c */
extern "C" int (*g_rsx_atmos_mode)(uint32_t rt_off);   /* rsx_d3d12_atmos.inc, toolkit 8061 */
extern "C" int (*g_pad_menu_jump)(int index, int from);   /* cellPad.c */
extern "C" int (*g_pad_menu_layout)(int* cursor, const short (**rects)[4], int* count);   /* cellPad.c */
extern "C" int  cellOskDialog_overlay_active(void);              /* cellOskDialog.c */
extern "C" int  cellOskDialog_overlay_key(unsigned vk);
extern "C" int  cellOskDialog_confirm_open(const wchar_t* prompt);
extern "C" int  cellOskDialog_confirm_poll(void);
extern "C" int  cellOskDialog_choice_open(const wchar_t* prompt, const wchar_t* left, const wchar_t* right);
#include "jsp_menu_lang.h"   // the pop-up texts per language (the game's own words), see feat_menu_pages.cpp
extern "C" const char* jsp_mp_lang(void);
/* the text of a pop-up window; one language per window: dlg is the language of the whole window (mpl: the shown language when every cell of the window is
 * ASCII, else English, the overlay font being ASCII only); the buffers stay valid (the dialog may keep the pointer); slots 0-2 and 3-5 are the two windows */
static const char* mpl(jml::Id a, jml::Id b, jml::Id c) { const jml::Id ids[3] = { a, b, c }; return jml::dialog_lang(ids, 3, jsp_mp_lang()) == jsp_mp_lang() ? jsp_mp_lang() : "en"; }   /* both pointers are stable */
static const wchar_t* mpw(int slot, jml::Id id, const char* dlg) { static std::wstring b[6]; const std::u16string u = jml::text_overlay(id, dlg); b[slot].assign(u.begin(), u.end()); return b[slot].c_str(); }
extern "C" void rsx_d3d12_request_close(void);                   /* rsx_d3d12_backend.c */
extern "C" int (*g_rsx_copy_rects)(short (*rects)[6], int max);   /* rsx_d3d12_backend.c */
extern "C" const uint32_t* (*g_rsx_stamp)(short* x, short* y, short* w, short* h, short* show_w, short* show_h);   /* rsx_d3d12_backend.c */
extern "C" const uint32_t* (*g_rsx_stamp2)(short* x, short* y, short* w, short* h, short* show_w, short* show_h);  /* rsx_d3d12_backend.c */
extern "C" int (*g_ppu_icall_hook)(uint32_t target, uint64_t* gpr);   /* ppu_loader.cpp */
/* jsp_settings.cpp: the settings the in-game pages change while the game runs (UI_SCALE, AA_MODE, MODEL_DETAIL, OBJECT_DISTANCE,
 * SHADOW_RANGE, FPS_COUNTER). jsp_setting_gen() moves at every change; the readers below cache their value and re-read when it moves. */
extern "C" int  jsp_setting_gen(void);
extern "C" int  jsp_setting_get(const char* key, char* out, int n);

/* feat_menu_pages.cpp (the two-page main menu, on by default; MENU_PAGES=0 turns it off) */
bool mp_on(); int mp_rows(); void mp_pad(uint32_t port, uint16_t* b); void psbar_tick();
void mp_tex_upload(uint32_t off, uint32_t w, uint32_t h, uint32_t fmt);
extern "C" __attribute__((weak)) int jsp_native_nav_busy(void);   /* jsp_net_native.cpp: 1 = a menu drive (hand-off / Discord Join) runs */
extern "C" __attribute__((weak)) int jsp_ps_pad(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly);   /* feat_port_settings.cpp (may be absent): 1 = the screen used the input */
extern volatile bool g_mp_training_start; extern volatile int g_mp_entry;
/* jsp_ghost_rec.cpp (ENHANCEMENT, opt-in JSP_GHOST_RECORD=1: the ghost CPU recorder, offline fights only); weak: absent = no recorder */
extern "C" volatile int g_ghost_rec_on;
extern "C" __attribute__((weak)) void jsp_ghost_rec_install(void);
extern "C" __attribute__((weak)) void jsp_ghost_rec_icall(uint32_t target, const uint64_t* gpr);
extern "C" __attribute__((weak)) void jsp_ghost_rec_pad(uint16_t* b, uint16_t* lx, uint16_t* ly, uint16_t rx, uint16_t ry);
/* jsp_ghost.cpp (ENHANCEMENT, opt-in JSP_GHOST_PLAY=<file>: a ghost plays a CPU slot through its AI driver, offline fights only) */
extern "C" volatile int g_ghost_play_on;
/* feat_ghost_training.cpp (GT0, offline only): a ghost match in Training is a standard match; weak: absent = no ghost match */
extern "C" __attribute__((weak)) int jsp_gt_match(void);        /* 1: this fight is a ghost match (Training's practice rules are off) */
extern "C" __attribute__((weak)) int jsp_gt_stage_time(void);   /* the time limit Stage Select locks: 0 Unlimited, 300 a ghost match */
extern "C" __attribute__((weak)) int jsp_gt_cs_can(void);       /* the opponent may be a ghost (an installed ghost of that fighter) */
extern "C" __attribute__((weak)) int jsp_gt_cs_on(void);
extern "C" __attribute__((weak)) void jsp_gt_cs_set(int on);
extern "C" __attribute__((weak)) void jsp_gt_tick(void);
extern "C" __attribute__((weak)) void jsp_gt_icall(uint32_t target, const uint64_t* gpr);   /* GT1: finds the fight's time rule object */
extern "C" __attribute__((weak)) void jsp_gt_pad(uint32_t port, uint16_t* b);   /* GT1: moves the game's Restart box to Yes once for a ghost request */
/* feat_3v3.cpp (3v3 Free Battle; weak: absent = no 3v3) */
__attribute__((weak)) void six_pad_lock(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly);
__attribute__((weak)) void six_pad_watch(uint32_t port, uint16_t* b);
__attribute__((weak)) void six_ask_pad(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly);
__attribute__((weak)) void six_icall(uint32_t target, uint64_t* gpr);
__attribute__((weak)) float six_ui_scale(uint32_t rt_off, const float* box, float* ax, float* ay);
/* feat_training_opts.cpp (more Training options: CPU Level and Behavior, position resets and saved positions, Support cooldown,
 * Infinite Victory Burst, the key line); weak: absent = the Training settings as before */
__attribute__((weak)) int train_opt_count(void);                 /* how many rows for the old Training settings menu */
__attribute__((weak)) const char* train_opt_line(int i);         /* a row's text, e.g. "CPU: Guard" */
__attribute__((weak)) void train_opt_press(int i);               /* Cross on a row */
__attribute__((weak)) int train_opt_dummy_ai(void);              /* 1: the training dummy is driven through its AI unit (its pad getters answer as usual) */
__attribute__((weak)) void train_opt_icall(uint32_t target, uint64_t* gpr);
__attribute__((weak)) void train_opt_pad(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly);
__attribute__((weak)) int train_opt_layer(int redraw);           /* 1: its key line or message is on the overlay and carries the Training readout (readout_tick) */
/* feat_training_menu.cpp (the two-window Training pause menu); weak: absent = the pause menu's Training settings row */
__attribute__((weak)) int train_menu_on(void);                   /* 1: the new menu replaces the pause menu's Training settings row */
__attribute__((weak)) int train_menu_hide(const float* box);     /* 1: this HUD draw is the game's own pause panel, under our windows: not drawn */
__attribute__((weak)) int train_menu_pad(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly);   /* 1: the menu took the pad read */
extern "C" __attribute__((weak)) int jsp_ps_active(void);        /* feat_port_settings.cpp (may be absent): its screen is up */
/* feat_model_preview.cpp (the Model Viewer in place of the grid on the 1 Player Character Select); weak: absent = the grid as before */
__attribute__((weak)) void model_preview_pad(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly);
__attribute__((weak)) void model_preview_icall(uint32_t target, uint64_t* gpr);
/* feat_arcade_coop.cpp (Arcade for 2 Players: a 1 Player / 2 Players window, Player 2 plays the partner in split screen); weak: absent = Arcade as before */
__attribute__((weak)) void arc_coop_pad(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly);
__attribute__((weak)) void arc_coop_icall(uint32_t target, uint64_t* gpr);   /* a test switch of that file */
int mp_page_now();   /* feat_menu_pages.cpp: 0 the top page, 1 Battle Modes */

namespace {

/* A live setting as a float / text: an in-game change, else the environment, else def / nullptr-like "". */
float setting_float(const char* key, float def) { char b[48]; return jsp_setting_get(key, b, sizeof b) ? (float)std::atof(b) : def; }
// Session-sensitive readers consume one coherent input tuple. This supplies
// configuration, not proof that every guest object/backend has applied it.
float session_setting_float(const jpss::ReaderValue& value, float def)
{
    return value.present ? (float)std::atof(value.text) : def;
}

/* Experiments (the maintainer 11-09: half-finished work stays out of the Features build): Group Camera and see-through
 * scenery, Turn-based, 6 fighters (SIX_*), the Balance log and knockdown research (KD_*, KO_TEST_MAX), action swaps,
 * the probes, the scripted menus and fights (AUTO_*), the Victory Gauge tests and the test-only pack swaps
 * (MODEL_BODY, FIGHTER_PACK, TGS_CHARSEL, FORCE_SLOTS). They are compiled in only with JSP_EXPERIMENTS=1 (the exp
 * line's build); there each still has its own switch. Without it their switches read as unset and their code is
 * left out. Training Mode, its settings (Unlimited Stamina, Free Camera, Hide HUD) and the time limit lock stay. */
#ifndef JSP_EXPERIMENTS
#define JSP_EXPERIMENTS 0
#endif
constexpr bool kExp = JSP_EXPERIMENTS != 0;
inline const char* exp_env(const char* name) { return kExp ? std::getenv(name) : nullptr; }

enum : uint32_t {
    GAMETYPE_DISC = 1,
    RET_NONE      = 2,      /* CELL_GAME_RET_NONE */
};

/* State of the current check session, as the overrides see it. */
bool        s_data_absent = false;   /* last GAMEDATA check found no data ... */
bool        s_created     = false;   /* ... and CreateGameData has not run since */
std::string s_dir;                   /* dirName of the last check */
/* PARAM.SFO for data being created, written at ContentPermit -- the point
 * firmware commits an install -- so an install that is interrupted leaves no
 * PARAM.SFO and is offered again on the next boot. */
std::vector<std::pair<std::string, std::string>> s_pending_sfo;

/* Host directory that /dev_hdd0/game/<dir> maps to (ppu_fs: PS3_HDD0_ROOT). */
std::string host_game_dir(const std::string& dir)
{
    const char* root = std::getenv("PS3_HDD0_ROOT");
    std::string r = root && *root ? root : ".";
    return r + "/game/" + dir;
}

bool file_exists(const std::string& p)
{
    FILE* f = std::fopen(p.c_str(), "rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

void set_ret(ppu_context* ctx, int32_t rc) { ctx->gpr[3] = (uint64_t)(int64_t)rc; }

/* Minimal PSF (PARAM.SFO) writer: UTF-8 string entries only, keys sorted as
 * the format requires. Little-endian header and index, as sfo_read_string in
 * cellGame.c expects. */
bool write_param_sfo(const std::string& path,
                     std::vector<std::pair<std::string, std::string>> kv)
{
    std::sort(kv.begin(), kv.end());
    std::vector<uint8_t> keys, data;
    struct Ent { uint16_t key_off; uint32_t len, max, data_off; };
    std::vector<Ent> ents;
    for (auto& e : kv) {
        Ent en;
        en.key_off = (uint16_t)keys.size();
        keys.insert(keys.end(), e.first.begin(), e.first.end());
        keys.push_back(0);
        en.len = (uint32_t)e.second.size() + 1;
        en.max = (en.len + 3u) & ~3u;
        en.data_off = (uint32_t)data.size();
        data.insert(data.end(), e.second.begin(), e.second.end());
        data.resize(data.size() + (en.max - (uint32_t)e.second.size()), 0);
        ents.push_back(en);
    }
    while (keys.size() % 4) keys.push_back(0);
    const uint32_t key_tab  = 0x14 + 0x10 * (uint32_t)ents.size();
    const uint32_t data_tab = key_tab + (uint32_t)keys.size();

    std::vector<uint8_t> out;
    auto u16 = [&](uint32_t v) { out.push_back(v & 0xFF); out.push_back((v >> 8) & 0xFF); };
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; i++) out.push_back((v >> (8 * i)) & 0xFF); };
    out.insert(out.end(), { 0x00, 'P', 'S', 'F' });
    u32(0x00000101);                  /* version 1.1 */
    u32(key_tab);
    u32(data_tab);
    u32((uint32_t)ents.size());
    for (auto& en : ents) { u16(en.key_off); u16(0x0204); u32(en.len); u32(en.max); u32(en.data_off); }
    out.insert(out.end(), keys.begin(), keys.end());
    out.insert(out.end(), data.begin(), data.end());

    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = std::fwrite(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    return ok;
}

std::string guest_cstr(uint32_t ea, size_t max)
{
    if (!ea) return std::string();
    const char* p = (const char*)(vm_base + ea);
    size_t n = 0;
    while (n < max && p[n]) n++;
    return std::string(p, n);
}

/* ---- HLE entry points ------------------------------------------------- */

/* cellGameDataCheck(type, dirName, size) */
void h_data_check(ppu_context* ctx)
{
    uint32_t type = (uint32_t)ctx->gpr[3];
    uint32_t dir_ea = (uint32_t)ctx->gpr[4], size_ea = (uint32_t)ctx->gpr[5];
    int32_t rc = cellGameDataCheck(type, (const char*)(uintptr_t)dir_ea, (void*)(uintptr_t)size_ea);
    std::fprintf(stderr, "[jstars-game] DataCheck(type=%u) t=%llums\n", type,
                 (unsigned long long)std::chrono::duration_cast<std::chrono::milliseconds>(
                     std::chrono::steady_clock::now().time_since_epoch()).count());

    s_dir = guest_cstr(dir_ea, 32);
    s_created = false;
    s_data_absent = false;
    if (type != GAMETYPE_DISC && !s_dir.empty()) {
        std::string sfo = host_game_dir(s_dir) + "/PARAM.SFO";
        if (rc == CELL_OK && !file_exists(sfo)) {
            /* A directory without PARAM.SFO is not game data. */
            std::printf("[jstars-game] DataCheck('%s'): directory has no PARAM.SFO -> RET_NONE\n",
                        s_dir.c_str());
            if (size_ea) vm_write32(size_ea + 4, 0);   /* sizeKB = 0 */
            rc = (int32_t)RET_NONE;
        }
        s_data_absent = (rc == (int32_t)RET_NONE);

        /* Firmware takes real time here (PARAM.SFO read, size accounting) and
         * the partition switch J-Stars does right after a successful check
         * opens every CPK on the Blu-ray drive, so on hardware the boot logo
         * (game/logo/logo_US_v.pak, ~0.8 MB streamed from game.cpk) has long
         * finished streaming before the CPKs are re-bound. Here the check and
         * the re-bind are instant, the re-bind lands mid-stream, the next
         * block's CRI load finds no binder (it falls back to a loose-file open
         * that fails), the file server skips that block, and its chunk parser
         * then memcpys ~470 MB over the job system's hash table.
         *
         * A fixed delay was not enough (a slower run lost the race again), so
         * hold the check until file streaming has gone quiet: at least
         * JSTARS_DATACHECK_MS (default 1000), then until no cellFsRead for
         * 750 ms, at most 15 s. */
        if (rc == CELL_OK) {
            const char* ms_env = std::getenv("JSTARS_DATACHECK_MS");
            int min_ms = ms_env ? std::atoi(ms_env) : 1000;
            if (min_ms > 0) {
                using namespace std::chrono;
                auto t0 = steady_clock::now();
                std::this_thread::sleep_for(milliseconds(min_ms));
                for (;;) {
                    unsigned long long quiet = GetTickCount64() - g_ppu_fs_last_read_ms;
                    if (quiet >= 750) break;
                    if (steady_clock::now() - t0 > seconds(15)) {
                        std::fprintf(stderr, "[jstars-game] DataCheck: file I/O never went quiet, continuing\n");
                        break;
                    }
                    std::this_thread::sleep_for(milliseconds(50));
                }
                std::fprintf(stderr, "[jstars-game] DataCheck held %lld ms for file I/O to settle\n",
                             (long long)duration_cast<milliseconds>(steady_clock::now() - t0).count());
            }
        }
    }
    set_ret(ctx, rc);
}

/* cellGameCreateGameData(init, tmp_contentInfoPath, tmp_usrdirPath) */
void h_create_game_data(ppu_context* ctx)
{
    uint32_t init_ea = (uint32_t)ctx->gpr[3];
    int32_t rc = cellGameCreateGameData((void*)(uintptr_t)init_ea,
                                        (char*)(uintptr_t)(uint32_t)ctx->gpr[4],
                                        (char*)(uintptr_t)(uint32_t)ctx->gpr[5]);
    if (rc == CELL_OK && init_ea && !s_dir.empty()) {
        /* CellGameSetInitParams: title[128], titleId[10], reserved[2], version[6]. */
        std::string title    = guest_cstr(init_ea + 0x00, 128);
        std::string title_id = guest_cstr(init_ea + 0x80, 10);
        std::string version  = guest_cstr(init_ea + 0x8C, 6);
        s_pending_sfo = { { "CATEGORY", "GD" }, { "TITLE", title }, { "TITLE_ID", title_id },
                          { "VERSION", version }, { "APP_VER", version } };
        std::printf("[jstars-game] CreateGameData('%s'): title='%s' id='%s' ver='%s' "
                    "(PARAM.SFO written at ContentPermit)\n",
                    s_dir.c_str(), title.c_str(), title_id.c_str(), version.c_str());
        s_created = true;
        s_data_absent = false;
    }
    set_ret(ctx, rc);
}

/* cellGameContentPermit(contentInfoPath, usrdirPath) */
void h_content_permit(ppu_context* ctx)
{
    uint32_t cip_ea = (uint32_t)ctx->gpr[3], usr_ea = (uint32_t)ctx->gpr[4];
    if (s_data_absent && !s_created) {
        /* Nothing to permit: no data and none created. Firmware returns empty
         * paths here and creates nothing. */
        std::printf("[jstars-game] ContentPermit: no game data for '%s' -> empty paths, nothing created\n",
                    s_dir.c_str());
        if (cip_ea) vm_write8(cip_ea, 0);
        if (usr_ea) vm_write8(usr_ea, 0);
        set_ret(ctx, CELL_OK);
        return;
    }
    int32_t rc = cellGameContentPermit((char*)(uintptr_t)cip_ea, (char*)(uintptr_t)usr_ea);
    if (rc == CELL_OK && s_created && !s_pending_sfo.empty()) {
        std::string sfo = host_game_dir(s_dir) + "/PARAM.SFO";
        bool ok = write_param_sfo(sfo, s_pending_sfo);
        std::printf("[jstars-game] ContentPermit: install of '%s' committed -> PARAM.SFO %s\n",
                    s_dir.c_str(), ok ? "written" : "NOT written");
        s_pending_sfo.clear();
        s_created = false;
    }
    set_ret(ctx, rc);
}

/* ---------------------------------------------------------------------------
 * PC wording for the save, install and trophy messages (PC_TEXT=0: off)
 *
 * The game's message boxes say "Do not turn off your PlayStation(R)3 system."
 * while it saves, loads, creates save data or installs. The texts live in the
 * game's packed data files (UTF-16LE, one string per entry, NUL-terminated),
 * which the decompressor SPU job (spujob_80B700, image 3) unpacks into guest
 * memory. Every PUT that job makes is checked for "PlayStation(R)3"; a string
 * holding it is rewritten in place with the PC wording ("close the game"),
 * shorter, so the rest of the entry is NUL padding and no offsets move.
 * The window reaches back 512 bytes so a string split across two PUTs is
 * caught on the second. PC_TEXT_DBG=1 logs every rewrite.
 * -----------------------------------------------------------------------*/
const int kDecompressorImage = 3;

struct TextRule { const char16_t* from; const char16_t* to; };
const TextRule k_text_rules[] = {
    { u"remove the hard disk drive or turn off \nthe PlayStation®3 system", u"close the game" },
    { u"turn off your PlayStation®3 system", u"close the game" },
    { u"switch off the PlayStation®3 system", u"close the game" },
};
/* Exit Game (EXIT_OPTION, below): the Options help texts for Cross-Save. */
const TextRule k_exit_rules[] = {
    { u"Upload or download game progress data.", u"Exit the game." },
    { u"Change game settings or Cross-Save.", u"Change game settings or quit." },
};
/* A string is looked at when it holds one of these. */
const char16_t* const k_text_markers[] = { u"PlayStation®3", u"Upload or download game progress", u"or Cross-Save." };

inline char16_t rd16(const uint8_t* p) { return (char16_t)(p[0] | (p[1] << 8)); }

void pc_text_put(int image_id, uint32_t ea, uint32_t size)
{
    if (image_id != kDecompressorImage || !vm_base || size < 2) return;
    static int dbg = -1;
    if (dbg < 0) { const char* e = std::getenv("PC_TEXT_DBG"); dbg = (e && e[0] != '0') ? 1 : 0; }
    uint32_t lo = ea >= 512u ? ea - 512u : 0u;
    MEMORY_BASIC_INFORMATION mi;                /* reach back only inside committed memory */
    if (!VirtualQuery(vm_base + ea, &mi, sizeof mi)) return;
    const uint32_t base = (uint32_t)((uint8_t*)mi.AllocationBase - vm_base);
    if (VirtualQuery(vm_base + lo, &mi, sizeof mi) && mi.State != MEM_COMMIT) lo = ea;
    if (lo < base) lo = ea;
    const uint32_t hi = ea + size;
    static int exit_text = -1;
    if (exit_text < 0) { const char* e = std::getenv("EXIT_OPTION"); exit_text = (!jsp_game_is_us() || (e && e[0] == '0')) ? 0 : 1; }   /* Exit Game is US only (below) */
    for (uint32_t a = lo; a + 2 <= hi; a++) {
        const uint8_t* p = vm_base + a;
        if ((p[0] != 'P' && p[0] != 'U' && p[0] != 'o') || p[1] != 0) continue;
        bool hit = false;
        for (const char16_t* m : k_text_markers) {
            size_t n = 0; while (m[n]) n++;
            if (a + 2 * n > hi) continue;
            bool same = true;
            for (size_t i = 0; i < n && same; i++) same = rd16(p + 2 * i) == m[i];
            if (same) { hit = true; break; }
        }
        if (!hit) continue;
        uint32_t s = a;                                       /* start: after a NUL or BOM */
        while (s >= lo + 2 && a - s < 1024) {
            const char16_t c = rd16(vm_base + s - 2);
            if (c == 0 || c == 0xFEFF) break;
            s -= 2;
        }
        uint32_t e = a;                                       /* end: the NUL */
        while (e + 2 <= hi && rd16(vm_base + e)) e += 2;
        if (e + 2 > hi) continue;                             /* rest not written yet */
        std::u16string str;
        for (uint32_t q = s; q < e; q += 2) str.push_back(rd16(vm_base + q));
        const std::u16string before = str;
        for (const TextRule& r : k_text_rules) {
            const std::u16string from(r.from), to(r.to);
            for (size_t at; (at = str.find(from)) != std::u16string::npos; )
                str.replace(at, from.size(), to);
        }
        if (exit_text)
            for (const TextRule& r : k_exit_rules) {
                const std::u16string from(r.from), to(r.to);
                for (size_t at; (at = str.find(from)) != std::u16string::npos; )
                    str.replace(at, from.size(), to);
            }
        if (str == before || str.size() > before.size()) { a = e; continue; }
        for (size_t i = 0; i < before.size(); i++) {         /* rewrite, NUL-pad the rest */
            const char16_t c = i < str.size() ? str[i] : 0;
            vm_base[s + 2 * i] = (uint8_t)c; vm_base[s + 2 * i + 1] = (uint8_t)(c >> 8);
        }
        if (dbg) {
            std::string ascii;
            for (char16_t c : str) ascii.push_back(c == '\n' ? '|' : (c < 0x80 ? (char)c : '?'));
            std::fprintf(stderr, "[pc-text] 0x%08X: \"%s\"\n", s, ascii.c_str());
        }
        a = e;
    }
}

/* ---------------------------------------------------------------------------
 * Exit Game in Options (EXIT_OPTION=0: off)
 *
 * The Options list's last entry, Cross-Save (PSN upload/download, dead on PC),
 * becomes Exit Game: Cross on it opens the port's Yes/No box (the text panel
 * in confirm mode); Yes closes the game window, No returns to the list. Read
 * from the game's own state (static data in the EBOOT, found by diffing
 * memory dumps on each screen, docs/archive/jstars-notes FINDINGS "Exit Game"):
 *   0x008E63FC  Options cursor, counted from the bottom (Cross-Save = 0)
 *   0x0096CD60 / 0x0096CCB8  2 / 2 while the Options list itself is up
 *   0x0095654C  5 on the Options list (9 in the Cross-Save submenu)
 * The pad filter sees every cellPadGetData: it swallows that Cross, drives
 * the box from the pad while it is open (the keyboard reaches it through the
 * window), then holds input back until every button is released.
 * -----------------------------------------------------------------------*/
/* Scene step 0x0094DEC4 for the menus: 4 after boot, but 3 once a battle has
 * been played (the maintainer 10-29: Exit Game missed after a fight with step 3). */
/* A fight is up while the HUD reads a fighter's health (getter 0x00085CEC, every
 * frame; never on the menu screens, pv1). 0x0094DEC4 is no scene step to rely on:
 * it read 5 in Options and something outside 0x10-0x14 in the maintainer's Training fight
 * (10-30: no refill and no log in that fight). */
volatile unsigned long long g_hud_ms = 0;
extern "C" { volatile uint32_t g_hud_calls = 0; }   // calls of the fight HUD draw func_00085CEC (jsp_net_game.cpp: the match session's start)
bool fight_hud_up() { return GetTickCount64() - g_hud_ms < 500; }

bool in_menu_scene()
{
    if (fight_hud_up()) return false;
    const uint32_t s = vm_read32(0x0094DEC4u);
    /* 3 after a fight, 4 normally, 5 in one of the maintainer's sessions (10-30, the whole
     * menu system: Exit Game and the Free Battle box both failed): not fixed
     * values, so everything before the loading steps (0xB on) counts. */
    return s < 0xB;
}

bool exit_option_on_entry()
{
    static int fallback_only = -1;   /* EXIT_OPTION_FALLBACK_ONLY=1: test the submenu back-out path */
    if (fallback_only < 0) { const char* e = std::getenv("EXIT_OPTION_FALLBACK_ONLY"); fallback_only = e && e[0] == '1'; }
    if (fallback_only) return false;
    /* 0x0096CD60/CCB8 were 2/2 here only until another Options submenu had
     * been opened (then 3/1, the maintainer 10-29), so they are not checked. Inside the
     * other submenus 654C stays 5 but the cursor keeps that entry's index
     * (1-4), so cursor 0 + 654C 5 is the list with Exit Game highlighted. */
    return vm_read32(0x008E63FCu) == 0 && vm_read32(0x0095654Cu) == 5 && in_menu_scene();
}

/* Ports 0 and 1, as free_battle_box (a controller is player 2 when Keyboard is chosen in the launcher). */
void exit_option_filter(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (port > 1) return;
    const uint16_t CROSS = 0x4000, CIRCLE = 0x2000, LEFT = 0x0080, RIGHT = 0x0020;
    const uint16_t START = 0x0008;   /* the menus take Start (Enter on the keyboard) as confirm too */
    static uint16_t prev_b[2] = { 0, 0 }, prev_dir_b[2] = { 0, 0 };
    static uint32_t owner = 0;
    static int state = 0;   /* 0 idle, 1 box open, 2 waiting for release, 3 backing out of Cross-Save */
    static int polls = 0;
    static uint32_t prev_screen = 0;
    uint16_t& prev = prev_b[port];
    uint16_t& prev_dir = prev_dir_b[port];
    const uint16_t cur = *b, pressed = (uint16_t)(cur & ~prev);
    prev = cur;
    const uint32_t screen = vm_read32(0x0095654Cu);   /* 5 Options list, 9 Cross-Save submenu */
    bool entered_submenu = false;
    if (port == 0) { entered_submenu = screen == 9 && prev_screen == 5; prev_screen = screen; }
    else entered_submenu = screen == 9 && prev_screen == 5;   /* port 1 polls after port 0 in the same frame */
    if (state == 2 || state == 3) {   /* the follow-up runs on the port that opened the box */
        if (port != owner) { *b = 0; *lx = 128; *ly = 128; return; }
    }
    if (state == 3) {
        /* The Cross-Save submenu opened anyway (the maintainer, 10-28: the press-time check
         * missed on his run): pulse Circle until the list is back, then ask. */
        polls++;
        if (screen == 5 || polls > 300) {
            state = cellOskDialog_confirm_open(L"Exit the game?") ? 1 : 2; prev_dir_b[0] = prev_dir_b[1] = 0;
            *b = 0;
        } else {
            *b = (uint16_t)(((polls / 4) & 1) ? 0 : CIRCLE);
        }
        *lx = 128; *ly = 128;
        return;
    }
    if (state == 0 && entered_submenu) {
        std::printf("[jstars-game] Exit Game: Cross-Save submenu opened, backing out\n");
        state = 3; polls = 0; owner = port; *b = 0;
        return;
    }
    if (state == 1) {
        if (!cellOskDialog_overlay_active()) {
            if (cellOskDialog_confirm_poll() == 1) {
                std::printf("[jstars-game] Exit Game: Yes, closing\n");
                rsx_d3d12_request_close();
            }
            state = 2;
        } else {
            /* d-pad or left stick moves the highlight, Cross presses, Circle = No */
            const uint16_t dir = (uint16_t)(((cur & LEFT) || *lx < 64) ? LEFT : ((cur & RIGHT) || *lx > 192) ? RIGHT : 0);
            if (dir && dir != prev_dir) cellOskDialog_overlay_key(dir == LEFT ? 0x25u : 0x27u);   /* VK_LEFT / VK_RIGHT */
            prev_dir = dir;
            if (pressed & CROSS) cellOskDialog_overlay_key(0x0Du);    /* VK_RETURN */
            if (pressed & CIRCLE) cellOskDialog_overlay_key(0x1Bu);   /* VK_ESCAPE */
        }
        *b = 0; *lx = 128; *ly = 128;
        return;
    }
    if (state == 2) {
        if (cur == 0) state = 0;
        else { *b = 0; return; }
    }
    const uint16_t OK = CROSS | START;
    if ((pressed & OK) && vm_read32(0x008E63FCu) == 0 && !exit_option_on_entry())
        std::printf("[jstars-game] Exit Game: %s at cursor 0 not taken (CD60=%u CCB8=%u 654C=%u)\n",
                    (pressed & CROSS) ? "Cross" : "Start", vm_read32(0x0096CD60u), vm_read32(0x0096CCB8u), screen);
    if ((pressed & OK) && vm_read32(0x008E63FCu) == 0 && !exit_option_on_entry())
        std::printf("[jstars-game]   scene step %u\n", vm_read32(0x0094DEC4u));
    if ((pressed & OK) && exit_option_on_entry() && cellOskDialog_confirm_open(L"Exit the game?")) {
        state = 1; owner = port; prev_dir_b[0] = prev_dir_b[1] = 0;
        *b = (uint16_t)(cur & ~OK);
    }
}

/* The entry's label is a picture, in two 512x64 DXT5 textures (RSX 0x88) the
 * game uploads into RSX memory: white letters normally, black ones while the
 * entry is highlighted. Before the backend reads a texture, swap those exact
 * bytes (one block compared, then FNV-1a of the whole image) for the same-
 * styled "Exit Game" (exit_label_light/dark.inc, drawn by docs/archive/jstars-notes/tools/
 * exit_label.ps1 and packed by dxt5enc.py). */
const uint8_t k_exit_label_light[32768] = {
#include "exit_label_light.inc"
};
const uint8_t k_exit_label_dark[32768] = {
#include "exit_label_dark.inc"
};
struct ExitLabel { uint8_t block[16]; uint32_t fnv; const uint8_t* with; const char* name; };
const ExitLabel k_exit_labels[] = {
    /* block 0x18A0 (row 3 of 4x4 blocks, column 10) of each Cross-Save picture */
    {{0x00,0xFF,0x49,0x92,0x24,0x49,0x92,0x24,0xDB,0xDE,0x00,0x00,0x5C,0x54,0x56,0x95}, 0x79C18A8Bu, k_exit_label_light, "normal"},
    {{0xFB,0x76,0xE0,0x23,0xB6,0x23,0x49,0x72,0xFF,0xFF,0xE3,0x18,0x09,0x03,0x02,0x80}, 0x9ACC2F24u, k_exit_label_dark, "highlighted"},
};

void exit_label_patch(uint32_t off, uint32_t w, uint32_t h, uint32_t fmt)
{
    if (w != 512 || h != 64 || (fmt & 0x9F) != 0x88 || !vm_base) return;
    uint8_t* p = vm_base + off;
    for (const ExitLabel& l : k_exit_labels) {
        if (std::memcmp(p + 0x18A0, l.block, 16)) continue;
        uint32_t hsh = 0x811C9DC5u;
        for (uint32_t i = 0; i < 32768u; i++) hsh = (hsh ^ p[i]) * 0x01000193u;
        if (hsh != l.fnv) continue;
        std::memcpy(p, l.with, 32768u);
        std::printf("[jstars-game] Exit Game: %s label swapped at 0x%08X\n", l.name, off);
        return;
    }
}

/* ---------------------------------------------------------------------------
 * Arrow keys in menus (MENU_ARROWS_DPAD=0: off)
 *
 * PAD_KEYS_SPLIT makes the arrows move the left stick only, so in a fight they
 * no longer fire d-pad commands. Menus need the d-pad though (the shop adds to
 * the cart with right), so outside a fight the arrows press it as well.
 * 0x0094DEC4 (static EBOOT data; memory sampled every 1.5 s through a match,
 * FINDINGS "Arrow keys") is the game's scene step: 4 in the menus (main menu,
 * shop, Options, J-Customize, character select), 0xF-0x13 from stage select
 * through loading and the intro, 0x14 for the fight itself, its pause menu
 * included.
 * -----------------------------------------------------------------------*/
volatile bool g_training_mode = false;
volatile int g_presence_stage = -1;   // ENHANCEMENT (Discord presence): the chosen stage's list index when stage select was last up, -1 unknown (presence_stage)

/* The port's own screen tracking. The menu objects are on the heap and move
 * (after Online Mode the main menu was at 0x48FEF150 instead of 0x48FAD1A0, pv1;
 * the maintainer's log had another object at the old address), and the menu state values
 * change with what was opened before. What does not change is the code: each
 * screen calls its own virtual methods every frame, and they are seen in the
 * indirect-call hook with the object in r3. A screen is up while its method was
 * called in the last moment and the object still has that vtable. */
struct SeenScreen { volatile uint32_t obj; volatile unsigned long long ms; };
SeenScreen g_seen_main, g_seen_charsel, g_seen_panel, g_seen_stage, g_seen_stage_time;
volatile uint32_t g_panel_objs[2] = { 0, 0 }; volatile unsigned long long g_panel_ms[2] = { 0, 0 };   /* the settings panels seen (two on the 2 Players Character Select) */

bool screen_up(const SeenScreen& sc, uint32_t vtable)
{
    const uint32_t obj = sc.obj;
    return obj && GetTickCount64() - sc.ms < 300 && vm_read32(obj) == vtable;
}

/* Called from the indirect-call hook. */
void screens_note(uint32_t target, uint32_t r3)
{
    SeenScreen* sc;
    switch (target) {
    case 0x001DE098u: sc = &g_seen_main; break;        /* main menu list and 1P/2P, vtable 0x0087D600 */
    case 0x0019AA74u: sc = &g_seen_charsel; break;     /* character select, vtable 0x0087C3D0 */
    case 0x0019E2E8u:                                  /* its panels: the settings panel, vtable 0x0087C4A0 */
        if (vm_read32(r3) != 0x0087C4A0u) return;
        {   /* the 2 Players screen has a panel for each player: both are remembered, and the one that is open (+0x2C = 2) is "the" panel */
            const unsigned long long now = GetTickCount64();
            int at = g_panel_objs[0] == r3 ? 0 : g_panel_objs[1] == r3 ? 1 : (g_panel_ms[0] <= g_panel_ms[1] ? 0 : 1);
            g_panel_objs[at] = r3; g_panel_ms[at] = now;
            const uint32_t cur = g_seen_panel.obj;
            if (cur && cur != r3 && now - g_seen_panel.ms < 300 && vm_read32(cur) == 0x0087C4A0u && vm_read32(cur + 0x2C) == 2u && vm_read32(r3 + 0x2C) != 2u) return;
        }
        sc = &g_seen_panel; break;
    case 0x0026EF94u: sc = &g_seen_stage; break;       /* stage select, vtable 0x0087FCF8 */
    case 0x00279F0Cu: sc = &g_seen_stage_time; break;  /* its time limit box, vtable 0x00880018 */
    default: return;
    }
    sc->obj = r3;
    sc->ms = GetTickCount64();
}

int arrows_press_dpad()
{
    return vm_read32(0x0094DEC4u) != 0x14 && !fight_hud_up();
}

/* INPUT_MODE=kbm: the mouse steers the camera (right stick) in the same scene. */
int in_fight()
{
    return vm_read32(0x0094DEC4u) == 0x14 || fight_hud_up();
}

/* INPUT_MODE=kbm: mouse menus (cursor shown, wheel, clicks) from the main menu
 * on: scene step 3/4 (menus) and 0xF (stage select), not title, loading, fight. */
/* Point-and-click layouts (INPUT_MODE=kbm), in the 1280x720 guest screen.
 * Main menu: 9 entries on a slant, cursor 0x00956550 (0 = J-Adventure ..
 * 8 = Options). Open while 0x0096CCB0 (the menu state machine's current state)
 * is 0x40D98E98: the same in every main-menu dump of 3 runs, other values in
 * the shop (..E50), Options (..E88), Free Battle and character select
 * (mm1/mm2/dumps1/dumps2 dumps). 0x0095654C stays 0 in the shop and Arcade's
 * character select too, so it cannot tell them apart.
 * Rects measured on the 720p main menu: rows 38.5 px apart from y 170. */
const short k_main_menu_rects[9][4] = {
    { 110, 151, 320, 190 }, { 140, 190, 330, 228 }, { 160, 228, 300, 267 },
    { 195, 267, 365, 306 }, { 230, 306, 415, 344 }, { 265, 344, 435, 383 },
    { 295, 383, 470, 421 }, { 320, 421, 445, 459 }, { 350, 459, 480, 498 },
};

/* The main menu list is up: no submenu open (0x0095654C 0; 2 = Free Battle's
 * 1 Player / 2 Players, 5 Options) on the main menu screen. */
bool main_list_open()
{
    return in_menu_scene() && vm_read32(0x0095654Cu) == 0 && screen_up(g_seen_main, 0x0087D600u);
}

int menu_layout(int* cursor, const short (**rects)[4], int* count)
{
    if (main_list_open()) {
        const uint32_t c = vm_read32(0x00956550u);
        const int n = mp_on() ? mp_rows() : 9;   /* the two-page menu shows 6 or 7 rows */
        if ((int)c >= n) return 0;
        *cursor = (int)c; *rects = k_main_menu_rects; *count = n;
        return 1;
    }
    return 0;
}

/* UI_SCALE=<0.5..1> (launcher slider): the fight HUD's size. In a fight
 * (scene step 0x14) the HUD is drawn into the 1280x720 composite 0x0C6ABF40
 * after the scene is copied there (FINDINGS "UI size"); menus are left alone.
 * The backend passes each HUD draw's box (NDC, y up); pieces go by cluster so
 * a cluster stays in one piece: the top bars and emblem toward the top centre,
 * the bottom-left player block (portraits, health, gauge, mode box) toward
 * the bottom-left corner, the map and timer toward the bottom-right corner.
 * Everything in between (name tags and markers that follow the fighters,
 * the full-screen copy, dialogs) keeps its size and place. */
bool training_active();
/* Training setting "Hide HUD" (the maintainer 11-04, for screenshots): every HUD draw of the fight, name tags included,
 * is shrunk to nothing off screen; the scene and full-screen effects stay. Through the same hook as UI_SCALE,
 * so HUD pieces that hook does not see (FINDINGS "UI size") would stay. */
static bool env_on(const char* n) { const char* e = std::getenv(n); return e && *e && *e != '0'; }
bool g_set_hidehud = env_on("HIDEHUD_TEST");   /* HIDEHUD_TEST=1 (test only): on from the start; empty or 0 is off */

/* The HUD's 1280x720 composite: 0x0C6ABF40 on v0.15, 0x0BFABF40 on v0.19 (the game's RSX local memory layout sits
 * 7 MB lower there; bench feature 2026-11-09_2125-uitgt, UI_TGT_DBG). */
bool hud_target(uint32_t rt_off)
{
    const uint32_t o = rt_off & 0x0FFFFFFFu;
    return o == 0x0C6ABF40u || o == 0x0BFABF40u;
}

float ui_scale(uint32_t rt_off, const float* box, float* ax, float* ay)
{
    if (six_ui_scale) { const float cs = six_ui_scale(rt_off, box, ax, ay); if (cs != 1.0f) return cs; }   /* feat_3v3.cpp: 3v3 Character Select layout */
    if (train_menu_hide && hud_target(rt_off) && train_menu_hide(box)) { *ax = 8.0f; *ay = 8.0f; return 0.0001f; }   /* the game's pause panel under the Training menu's windows */
    static float s = -1.0f;
    static int sgen = -1;
    if (s < 0.0f || sgen != jsp_setting_gen()) {   /* live: the in-game Graphics page changes it */
        sgen = jsp_setting_gen();
        s = setting_float("UI_SCALE", 1.0f);
        if (s < 0.5f) s = 0.5f;
        if (s > 1.0f) s = 1.0f;
    }
    const bool hide = g_set_hidehud && training_active();
    if ((s >= 1.0f && !hide) || !hud_target(rt_off)) return 1.0f;
    { static int dbg = -1; static uint32_t last = 0xFFFFFFFFu;
      if (dbg < 0) dbg = std::getenv("UI_SCALE_DBG") ? 1 : 0;
      const uint32_t st = vm_read32(0x0094DEC4u);
      if (dbg && st != last) { last = st; std::fprintf(stderr, "[UIDBG] scene step %u\n", st); } }
    /* 0x14 is the fight, but the step drops to 0x13 for a frame now and then
     * during it (ui6 log), and the HUD already shows at 0x13 before the fight
     * starts: both count, or the HUD pops to full size for a frame. */
    { const uint32_t st = vm_read32(0x0094DEC4u); if (st != 0x13 && st != 0x14 && !fight_hud_up()) return 1.0f; }
    /* Split screen (2 players on different teams) has its own HUD layout;
     * the 1P clusters below would scatter it, so it keeps its size. Each frame
     * the HUD starts with the full-screen copy of the scene (resets the flag)
     * and, in split screen, four team boxes x -1..0 / 0..1, y 0.647..1 /
     * -1..-0.353 (FINDINGS "2-player split screen"). */
    static bool split = false;
    /* The name tags over the fighters are drawn right after the scene copy, before every other HUD part: name
     * strip and text, plate, bars. They follow the fighter into the top or bottom cluster's area, and going by
     * position there split the bars from the plate (the maintainer 10-30, pf1). So they are told apart by order and height:
     * the first part of another height ends them for that frame. */
    static bool tags = false;
    /* The Victory Burst banner (a row per fighter: star, "Friendship Burst!" text, name bar, 720p y 555-630,
     * x 640-1240) sits across the bottom-left and bottom-right areas: shrunk by area its star went to the
     * corner, its bar and name to the map's corner and its text stayed (the maintainer 11-04 screenshot). The fight
     * HUD is hidden while it shows, so a frame with banner pieces keeps the whole bottom at full size. The
     * piece that tells: the "Friendship Burst!" text (centre x 0.15..0.35, 0.3..0.45 wide, 0.055..0.078 high,
     * on screen), where no fight HUD part sits; looked at after the name tags, which have the same width but
     * are taller and also come off screen (vb7 log). Seen in this frame or the one before. */
    static bool banner_prev = false, banner_cur = false;
    static float s_bbox[4] = { 0, 0, 0, 0 };   /* UI_SCALE_DBG: the first banner piece of the frame */
    if (box[2] - box[0] > 1.8f && box[3] - box[1] > 1.8f) {   /* full-screen pass */
        /* only the scene copy (exactly -1..1) starts a frame; other big quads
         * (fades, the vs5 overlay at +-1.05) come later in the same frame */
        if (box[0] > -1.001f && box[1] > -1.001f && box[2] < 1.001f && box[3] < 1.001f) {
            split = false; tags = true;
            if (banner_cur != banner_prev) {
                static int bdbg = -1; if (bdbg < 0) bdbg = std::getenv("UI_SCALE_DBG") ? 1 : 0;
                if (bdbg) std::fprintf(stderr, "[UIDBG] burst banner %s t=%llu (%+.3f..%+.3f, %+.3f..%+.3f)\n", banner_cur ? "on" : "off",
                                       (unsigned long long)GetTickCount64(), s_bbox[0], s_bbox[2], s_bbox[1], s_bbox[3]);
            }
            banner_prev = banner_cur; banner_cur = false;
        }
        return 1.0f;
    }
    if (hide) { *ax = 8.0f; *ay = 8.0f; return 0.0001f; }   /* Hide HUD: to a point well off screen */
    if (box[0] <= -0.99f && box[2] >= -0.01f && box[2] <= 0.01f && box[1] >= 0.62f && box[3] >= 0.99f) split = true;
    if (box[0] <= -0.99f && box[2] >= -0.01f && box[2] <= 0.01f && box[1] <= -0.99f && box[3] > -0.4f && box[3] < -0.3f) split = true;   /* bottom box, drawn first */
    if (box[0] <= -0.99f && box[2] >= 0.99f && box[3] - box[1] < 0.1f && box[1] > 0.6f && box[3] < 0.7f) split = true;   /* separator strip */
    if (split) return 1.0f;
    if (tags) {
        const float w = box[2] - box[0], h = box[3] - box[1];
        if (w < 0.7f && ((h > 0.03f && h < 0.05f) || (h > 0.078f && h < 0.098f) || (h > 0.19f && h < 0.22f))) return 1.0f;
        tags = false;
    }
    { const float bcx = (box[0] + box[2]) * 0.5f, bcy = (box[1] + box[3]) * 0.5f, bw = box[2] - box[0], bh = box[3] - box[1];
      if (box[0] > -1.0f && box[2] < 1.0f && bcy > -0.76f && bcy < -0.48f && bh > 0.055f && bh < 0.078f &&
          bcx > 0.15f && bcx < 0.35f && bw > 0.3f && bw < 0.45f)
      { if (!banner_cur) { s_bbox[0] = box[0]; s_bbox[1] = box[1]; s_bbox[2] = box[2]; s_bbox[3] = box[3]; } banner_cur = true; } }
    const float cx = (box[0] + box[2]) * 0.5f, cy = (box[1] + box[3]) * 0.5f;
    if (cy > 0.65f) { *ax = 0.0f; *ay = 1.0f; return s; }                  /* top: y < 126 px (bars, emblem, its pointer) */
    /* 3v3: a third fighter's face icon in the player block sits just above the partner icon, centre y -0.44 / -0.39 (boxes
     * -0.714,-0.501..-0.629,-0.387 and -0.724,-0.502..-0.628,-0.269 measured at 50 %), above the bottom line below, so it
     * kept its full size at a smaller HUD size. Small pieces left of x -0.6 down to y -0.3 go with the bottom-left block. */
    if (cx < -0.6f && cy < -0.3f && cy >= -0.45f && box[2] - box[0] < 0.15f && box[3] - box[1] < 0.3f && !banner_prev && !banner_cur) { *ax = -1.0f; *ay = -1.0f; return s; }
    if (cy < -0.45f && !banner_prev && !banner_cur) {                      /* bottom: y > 522 px */
        if (cx < 0.2f)  { *ax = -1.0f; *ay = -1.0f; return s; }            /* x < 768 px */
        if (cx > 0.45f) { *ax = 1.0f;  *ay = -1.0f; return s; }            /* x > 928 px */
    }
    return 1.0f;
}

/* AA_MODE=off|fxaa|fxaa2|smaa (launcher): edge smoothing, in fights only, on the scene as it is
 * copied into the HUD's target: menus and the HUD are left alone. Same fight test as ui_scale.
 * SHARPEN adds the sharpen pass on the same copy (below). */
int aa_mode(uint32_t rt_off)
{
    static int m = -1;
    static int mgen = -1;
    if (m < 0 || mgen != jsp_setting_gen()) {   /* live: the in-game Graphics page changes it */
        mgen = jsp_setting_gen();
        char e[32];
        const bool set = jsp_setting_get("AA_MODE", e, sizeof e) != 0;
        m = !set ? 0 : !std::strcmp(e, "fxaa") ? 1 : !std::strcmp(e, "fxaa2") ? 2 : !std::strcmp(e, "smaa") ? 3 : 0;
    }
    /* ENHANCEMENT: SHARPEN=<1..100> (settings: Sharpening): toolkit 2519 sharpens the same scene copy after the smoothing; asked for
     * with +16 on the answer. Read once: the pass keeps the strength it was first built with (a change applies at the next start). */
    static int sh = -1;
    if (sh < 0) { const char* e = std::getenv("SHARPEN"); sh = (e && std::atoi(e) > 0) ? 16 : 0; }
    if ((!m && !sh) || !hud_target(rt_off)) return 0;
    const uint32_t st = vm_read32(0x0094DEC4u);
    return st == 0x13 || st == 0x14 || fight_hud_up() ? (m | sh) : 0;
}

/* ATMOS_HAZE / ATMOS_RAYS / ATMOS_DUST / ATMOS_SKY / ATMOS_LOG (toolkit 8061/8062, off by default): the atmosphere
 * passes run after the scene is copied into the HUD's target, in fights only (the same test as aa_mode), so menus
 * and the HUD are left alone. Read-only: it reads the scene step, it writes nothing. */
int atmos_mode(uint32_t rt_off)
{
    if (!hud_target(rt_off)) return 0;
    const uint32_t st = vm_read32(0x0094DEC4u);
    return st == 0x13 || st == 0x14 || fight_hud_up() ? 1 : 0;
}

/* Point-and-click: move the main menu's cursor straight to the entry next to
 * the hovered one (the maintainer: no stepping through the list); cellPad's one d-pad
 * step then lands on it, so the game moves its highlight itself (pc5: writing
 * the cursor onto the target directly left the highlight on the old entry). */
int menu_jump(int target, int from)
{
    const int index = target > from ? target - 1 : target + 1;
    if (!(main_list_open()) || index < 0 || index > 8) return 0;
    /* 0x00956550 alone is only a copy (pc4: the game put it back). The menu
     * keeps the index as u16 in six fields of the menu object too (mm1, mm2,
     * dumps1): write them all. */
    static const uint32_t k_cursor_u16[6] = { 0x46u, 0x272u, 0x39Eu, 0x4F2u, 0x4FAu, 0x63Eu };
    const uint32_t cur = vm_read32(0x00956550u);
    const uint32_t menu = g_seen_main.obj;
    for (uint32_t a : k_cursor_u16)
        if (vm_read16(menu + a) != cur) return 0;   /* layout not as measured: step instead */
    for (uint32_t a : k_cursor_u16) vm_write16(menu + a, (uint16_t)index);
    vm_write32(0x00956550u, (uint32_t)index);
    return 1;
}

int in_mouse_menus()
{
    /* FIX (test15 review 2): a mouse hover writes the menu cursor straight into game memory, past the menu drive's pad gate: off while a drive runs */
    if (jsp_native_nav_busy && jsp_native_nav_busy()) return 0;
    const uint32_t s = vm_read32(0x0094DEC4u);
    return !fight_hud_up() && (s < 0xB || s == 0xF);
}

/* TRAINING_PROBE=1 (research only): counts the indirect calls made 10-30 s into
 * a fight, per target and per object, and prints them with a dump of every pad
 * object. Used to find the CPU fighters' pads (called on the 3 CPU fighters,
 * not on the human's). */
struct ProbeStat { unsigned count; int n; uint32_t obj[8]; unsigned objc[8]; int nr4; uint32_t r4[6]; };
std::unordered_map<uint32_t, ProbeStat>* g_probe = nullptr;
std::mutex g_probe_mu;
volatile int g_probe_on = 0;   /* 0 off, 1 counting, 2 done */

void probe_icall(uint32_t target, uint32_t r3, uint32_t r4)
{
    if (!kExp) return;   /* experiment */
    std::lock_guard<std::mutex> lk(g_probe_mu);
    if (g_probe_on != 1) return;
    ProbeStat& st = (*g_probe)[target];
    st.count++;
    { int k = 0; for (; k < st.nr4; k++) if (st.r4[k] == r4) break;
      if (k == st.nr4 && st.nr4 < 6) st.r4[st.nr4++] = r4; }
    for (int i = 0; i < st.n; i++) if (st.obj[i] == r3) { st.objc[i]++; return; }
    if (st.n < 8) { st.obj[st.n] = r3; st.objc[st.n] = 1; st.n++; }
}

bool probe_called_on(uint32_t target, uint32_t obj)
{
    auto it = g_probe->find(target);
    if (it == g_probe->end()) return false;
    for (int k = 0; k < it->second.n; k++) if (it->second.obj[k] == obj) return true;
    return false;
}

void probe_tick()
{
    if (!kExp) return;   /* experiment */
    static unsigned long long fight_t0 = 0;
    if (g_probe_on == 2) return;
    if (vm_read32(0x0094DEC4u) != 0x14) return;
    const unsigned long long now = GetTickCount64();
    if (!fight_t0) fight_t0 = now;
    if (g_probe_on == 0 && now - fight_t0 > 10000) {
        std::lock_guard<std::mutex> lk(g_probe_mu);
        g_probe = new std::unordered_map<uint32_t, ProbeStat>(); g_probe_on = 1;
        std::printf("[probe] counting\n");
    } else if (g_probe_on == 1 && now - fight_t0 > 30000) {
        std::lock_guard<std::mutex> lk(g_probe_mu);
        g_probe_on = 2;
        auto pads = g_probe->find(0x0009D6A8u);
        if (pads != g_probe->end()) {
            const ProbeStat& st = pads->second;
            for (int i = 0; i < st.n; i++) {
                const uint32_t o = st.obj[i];
                if (vm_read32(o) != 0x00875858u) continue;
                std::printf("[probe] pad %08X %s\n", o, probe_called_on(0x0009D680u, o) ? "cpu" : "human?");
                for (uint32_t off = 0; off < 0x300; off += 16) {
                    std::printf("[probe] pad %08X +%03X:", o, off);
                    for (uint32_t w = 0; w < 16; w += 4) std::printf(" %08X", vm_read32(o + off + w));
                    std::printf("\n");
                }
            }
        }
        for (auto& kv : *g_probe) {
            const ProbeStat& st = kv.second;
            if (st.count < 200) continue;
            std::printf("[probe] t %08X n %u objs %d:", kv.first, st.count, st.n);
            for (int i = 0; i < st.n; i++)
                std::printf(" %08X/%08X x%u", st.obj[i], (st.obj[i] && st.obj[i] < 0xF0000000u) ? vm_read32(st.obj[i]) : 0u, st.objc[i]);
            std::printf("\n");
        }
        std::printf("[probe] done\n");
        std::fflush(stdout);
    }
}

/* TRAINING_PROBE_FLAG=<file> (research only): count while that file exists;
 * when it goes away, print every target called in that window (with up to 6
 * distinct r4 values) and get ready for the next window. */
void probe_flag_tick()
{
    if (!kExp) return;   /* experiment */
    static const char* path = exp_env("TRAINING_PROBE_FLAG");
    static int window = 0;
    if (!path) return;
    const bool on = GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    std::lock_guard<std::mutex> lk(g_probe_mu);
    if (on && g_probe_on != 1) {
        if (!g_probe) g_probe = new std::unordered_map<uint32_t, ProbeStat>();
        g_probe->clear(); g_probe_on = 1; window++;
        std::printf("[probe] window %d counting\n", window);
    } else if (!on && g_probe_on == 1) {
        g_probe_on = 0;
        for (auto& kv : *g_probe) {
            const ProbeStat& st = kv.second;
            std::printf("[probe] w%d t %08X n %u objs %d r4:", window, kv.first, st.count, st.n);
            for (int k = 0; k < st.nr4; k++) std::printf(" %X", st.r4[k]);
            std::printf(" |");
            for (int i = 0; i < st.n && i < 3; i++) std::printf(" %08X/%08X", st.obj[i], (st.obj[i] && st.obj[i] < 0xF0000000u) ? vm_read32(st.obj[i]) : 0u);
            std::printf("\n");
        }
        std::printf("[probe] window %d done\n", window);
        std::fflush(stdout);
    }
}

/* The battle setup character select edits (FINDINGS "Training mode step 3"):
 * one 0x2C record per slot at 0x009540E4 (0 P1, 1 P1's partner, 2 the
 * opponent, 3 the opponent's partner; the pads' +0x14 slot numbers), with +0x00
 * driver (0 Player 1, 2 CPU), +0x08 state (0 picked, 1 random, 2 not taking
 * part), +0x0C character, +0x18 COM level (0-4 = 1-5 stars). */
uint32_t setup_field(int slot, uint32_t off) { return 0x009540E4u + 0x2Cu * (uint32_t)slot + off; }

/* 0-star choice: the slots whose CPU is a training dummy. The game keeps COM
 * level 0 (1 star); the port draws it as 0 stars and empties that CPU's pad. */
volatile bool g_dummy[4] = { false, false, false, false };
/* Set when Training Mode is chosen: the first character select of the session puts the CPU opponent (slot 2) at
 * 0 stars, the training dummy (TRAINING_STARS_DEFAULT=0: off, the game's own level as before). */
volatile bool g_zero_star_pending = false;
volatile int g_dummy_live = 0;

/* In a fight the pads number the fighters that take part, in setup order
 * (cs7: P1 against one opponent gave the opponent's pad slot 1, not 2). */
int training_dummy_mask()
{
    int m = 0, fighter = 0;
    for (int k = 0; k < 4; k++) {
        if (vm_read32(setup_field(k, 0x08)) == 2) continue;   /* not taking part */
        if (g_dummy[k] && vm_read32(setup_field(k, 0x00)) == 2 && vm_read32(setup_field(k, 0x18)) == 0) m |= 1 << fighter;
        fighter++;
    }
    return m;
}

/* Every fighter reads its buttons from a pad object (vtable 0x00875858): the
 * human's is filled from the controller, a CPU's by the AI. Its getters test
 * bits of +0x204/+0x20C/+0x210/+0x214. The dummy's getters answer "nothing
 * pressed". pr2 dump: +0x14 is the fighter's slot (0 P1, 1 P1's partner, 2-3 the
 * other team) and +0x18 the driver (1 human pad, 3 CPU).
 * TRAINING_DUMMY_TEST=<hex slot mask> (test): those slots are dummies if CPU. */
bool training_pad_getter(uint32_t target)
{
    switch (target) {
    case 0x0009D5ACu: case 0x0009D680u: case 0x0009D6A8u: case 0x0009D6D0u:
    case 0x0009D6D8u: case 0x0009D728u: case 0x0009D750u: return true;
    default: return false;
    }
}

/* Training mode is on while the player is in it (chosen in the Free Battle box,
 * off again once the main menu shows), or always with TRAINING_TEST=1. */
bool g_training_test = false;

bool training_active() { return g_training_test || g_training_mode; }
/* GT0 (the UX review B2): Training's practice rules (no KO, refill, readout, the dummy) hold in practice only; a ghost match is a standard
 * match (feat_ghost_training.cpp). training_active() still says "Training" (the menus, the slot locks, the pause menu). */
bool training_practice_rules() { return training_active() && !(jsp_gt_match && jsp_gt_match()); }

/* Impossible AI (the maintainer's design, 2026-11-15/16; Free Battle only). On Character Select, Right at 5 stars on a
 * CPU's COM Level row turns it on for that slot (the level stays 5 stars; the stars turn orange-red, toolkit 2920), Left
 * turns it off again, Right once more lets the game wrap to 1 star. In the fight the slot's fighter gets AI level 19 (the
 * top of the game's own tables), a guard on every frame without a defence, a Just Guard on every just-guardable hit, and
 * holds its guard instead of attacking into a counter. Test switch IMP_MENU_BITS=<bits> (default 771: 1 level 19,
 * 2 guard, 256 Just Guard, 512 holding back). The guard, Just Guard and holding back come from the entry hooks in
 * port/lift_game_hooks.json; without them (another EBOOT) only the level applies. */
volatile bool g_imp_slot[4] = { false, false, false, false };
/* KOs to win (2026-11-15, Free Battle only): set on Stage Select with L1 (down to 1) and R1 (up to 5), shown under the Time
 * Limit box; 3 is the game's own. g_ko_fb: the last Stage Select was Free Battle's, so the fight uses it. */
volatile int g_ko_win = 3;
volatile bool g_ko_fb = false;
/* The Impossible fight (2026-11-15/16): chosen in a window when Free Battle's Character Select opens ("Free Battle" or
 * "Impossible"). 0 normal, 1 Impossible 2 vs 1 (the players on red, the Impossible CPU alone on blue). */
volatile int g_imp_mode = 0;
volatile bool g_imp_no_partner = false;
volatile uint32_t g_ko_counter[2] = { 0, 0 };   /* the fight's two KO counter objects, red first (lower address), from the heap search */
/* ENHANCEMENT (online match end): jsp_net_game.cpp turns on g_ko_track for a rollback match so the KO counters are found even with the
 * default KO count; jsp_fight_ko_winner (jsp_fight_hash.cpp) reads them through g_ko_counter_addr. */
extern "C" { volatile int g_ko_track = 0; }   /* same form as g_hud_calls (inside this file's namespace) */
extern "C" { uint32_t g_ko_counter_addr(int side) { return side >= 0 && side < 2 ? g_ko_counter[side] : 0u; } }
/* FIX (online rematch): the heap search's state (was static in the scan), so a reset can clear it with the addresses. */
int g_ko_found = 0;
unsigned long long g_ko_last_scan = 0;
/* FIX (online rematch): forget the last fight's KO counters (addresses and search state), so a rematch finds its own and never reads the old
 * fight's (jsp_fight_hash_reset_fight calls it; main thread, between fights). */
extern "C" { void jsp_ko_counters_reset(void) { g_ko_counter[0] = 0; g_ko_counter[1] = 0; g_ko_found = 0; g_ko_last_scan = 0; } }
volatile int g_ko_limit_now = 0;                 /* the limit written this fight (0 = the game's own) */
volatile unsigned long long g_vs_screen_ms = 0;  /* the VS loading screen after Stage Select (classes 0x00882220, 0x008822C8, 0x00882378): last call */
int imp_bits_for(uint32_t unit_index, uint32_t team)
{
    static const int menu_bits = [] { const char* e = std::getenv("IMP_MENU_BITS"); return e ? std::atoi(e) : 771; }();   /* test only */
    if (g_imp_mode > 0) return team == 1 ? menu_bits : 0;   /* the Impossible fight: the CPU on blue */
    if (unit_index > 3) return 0;
    const int slot = unit_index == 1 ? 2 : unit_index == 2 ? 1 : (int)unit_index;   /* battle unit order: slots 0, 2, 1, 3 */
    return g_imp_slot[slot] ? menu_bits : 0;
}


/* Training mode (the maintainer's plan, step 1): no
 * fighter is knocked out and health refills after 1.5 s without a hit.
 * Fighter health lives in each fighter object, x100: +0x90 current (it
 * regenerates up to +0x94), +0x94 the recoverable part, +0x98 max. Damage goes
 * through the virtual call 0x00085B84 (obj, damage to +0x90, damage to +0x94),
 * which checks for the KO right after subtracting, so the cap has to happen
 * before it runs: the indirect-call hook shrinks the damage to leave 1 health. */
struct TrainFighter { uint32_t obj; unsigned long long last_hit; };
/* The gauges over the characters (class 0x00879DA0) show the combo number: +0x3EC is 1 while it is up and
 * +0x3F0 the hit count; both go back to 0 when it goes away, about 0.9 s after the last hit of a combo (pf3). */
uint32_t g_combo_gauge[8]; int g_ncombo_gauge = 0;
unsigned long long g_combo_end = 0;   /* when the last combo number went away */
bool g_combo_up = false;
TrainFighter g_train[8];
volatile int g_train_count = 0;
/* The motion each fighter is in. A fighter's motion object (class 0x00873128) is at its health object +0x3C, and
 * 0x00029E04 (object, motion, action) starts a motion on it. Motion 0 is standing: a hit fighter is back in it when
 * its hit reaction, the knockdown and the get-up are over (a knocked-down dummy: about 3 s after the last hit). */
struct TrainMotion { uint32_t obj, motion; unsigned long long since; };
TrainMotion g_tmot[16];
volatile int g_ntmot = 0;
void train_motion(uint32_t obj, uint32_t motion)
{
    const unsigned long long now = GetTickCount64();
    const int n = g_ntmot;
    for (int i = 0; i < n; i++)
        if (g_tmot[i].obj == obj) {
            if (g_tmot[i].motion != motion) { g_tmot[i].motion = motion; g_tmot[i].since = now; }
            return;
        }
    if (n < 16) { g_tmot[n].obj = obj; g_tmot[n].motion = motion; g_tmot[n].since = now; g_ntmot = n + 1; }
}

bool training_fight_scene()
{
    return fight_hud_up();
}

/* TRAINING_TEST_LOW=N (test only): a fighter starts the fight at N/100
 * health, so a few hits would knock it out without the cap. */
int training_low()
{
    static int low = -1;
    if (low < 0) { const char* e = std::getenv("TRAINING_TEST_LOW"); low = e ? std::atoi(e) : 0; }
    return low;
}

int training_find(uint32_t obj)
{
    for (int i = 0; i < g_train_count; i++) if (g_train[i].obj == obj) return i;
    return -1;
}

/* Balance log (run\balance_log.txt, written in Training, new each launch): every hit
 * with its return addresses, P1's button changes and the fighters' stat fields, so a
 * Training session can be matched to moves afterwards (docs\archive\jstars-notes\Balance). */
FILE* g_bal = nullptr;
uint32_t g_bal_obj[8];
int g_bal_nobj = 0;

/* ENHANCEMENT (display only, on by default in Training, TRAINING_READOUT=0 off): the Training readout (jsp_train_readout.h), the last
 * hit's damage, the combo's hits and total, both fighters' health and Stamina, top right. Fed from the damage call @0x00085B84 (on the
 * game's thread) and from training_tick (the pad poll), so its state is behind a lock; drawn by readout_tick. It writes nothing to the game. */
jptr::Readout g_readout;
std::mutex g_readout_mu;
bool g_readout_drawn = false;   /* the overlay holds the readout (close it only then, so other overlay users are not wiped) */
bool g_readout_show = false;    /* the readout is to be seen now (readout_tick); read by jsp_tr_readout_draw */
/* This fight: Player 1 has entered its first state, so the intros are over and the fighters can move (the indirect call 0x0004296C with
 * +4 == 0, the sign the test auto-pilot waits for; ASSUMPTION: measured on the US disc, not read from the game's code). Set on the
 * game's thread, cleared by readout_tick when the scene word shows a menu or a loading screen. The readout waits for it: it is not
 * shown over the intros (the maintainer 2026-11-25). Display only: nothing of the game is written. */
std::atomic<bool> g_p1_can_move{false};
int g_ghost_stage = -1, g_ghost_time = -1;   /* Stage Select's +0x6C and +0x78 as last seen, for the ghost recorder's header */
bool g_readout_carried = false; /* feat_training_opts.cpp's drawing carries the readout (its key line is on the same layer) */

FILE* bal_file()
{
    if (!kExp) return nullptr;   /* experiment */
    static bool tried = false;
    if (!tried) { tried = true; g_bal = std::fopen("balance_log.txt", "w"); }
    return g_bal;
}

/* No knockdowns in Training (the maintainer 11-03), so every attack can be tried on the dummy: the first time a hit comes
 * from an attack file (slots of 0x9C bytes, reaction at +0x39) or a projectile file (rows of 232 bytes, reaction at
 * +0xAF), every damaging entry whose reaction knocks down is set to 1, a plain flinch (numbers: Balance/Knockdowns.md).
 * The old bytes are kept and put back when the Training fight ends. TRAINING_KNOCKDOWN=1 keeps the game's own. */
extern bool g_tb_mode;
struct KdUndo { uint32_t ea; uint8_t v; };
std::vector<KdUndo> g_kd_undo;
std::vector<uint32_t> g_kd_files;
/* Off since 11-05 (the maintainer: the normal Training Mode, fighters get knocked away like normal); TRAINING_NO_KNOCKDOWN=1 turns it on again. */
bool training_no_knockdown() { static const bool on = exp_env("TRAINING_NO_KNOCKDOWN") != nullptr; return on && training_active() && !g_tb_mode; }
bool kd_knocks(uint8_t v) { return (v >= 3 && v <= 6) || (v >= 8 && v <= 12) || v == 14 || (v >= 17 && v <= 21); }
void kd_flatten(uint32_t base, uint32_t stride, uint32_t dmg_off, uint32_t react_off)
{
    if (!training_no_knockdown()) return;
    for (uint32_t b : g_kd_files) if (b == base) return;
    g_kd_files.push_back(base);
    const uint32_t n = vm_read32(base);
    int changed = 0;
    for (uint32_t k = 0; k < n && k < 2000; k++) {
        const uint32_t e = base + 0x10u + k * stride;
        const uint8_t v = vm_read8(e + react_off);
        (void)dmg_off;   /* rows without damage count too: Gintoki's special knocked down from them (nk1) */
        if (!kd_knocks(v)) continue;
        g_kd_undo.push_back({ e + react_off, v });
        vm_write8(e + react_off, 1);
        changed++;
    }
    std::printf("[training] no knockdowns: file %08X, %d of %u entries\n", base, changed, n); std::fflush(stdout);
}
void kd_restore()
{
    if (g_kd_files.empty()) return;
    for (const KdUndo& u : g_kd_undo) vm_write8(u.ea, u.v);
    std::printf("[training] knockdowns put back: %zu entries\n", g_kd_undo.size()); std::fflush(stdout);
    g_kd_undo.clear(); g_kd_files.clear();
}
/* At the start of a Training fight, find every loaded attack file and projectile file and flatten them before any
 * hit: done only at the first hit, a fighter's first special still knocked the dummy down (Gintoki, nk2). A file is
 * the entry count, three zero words, then the entries, in the packs' area (0x41000000-0x42000000 in nk3). At least
 * 85% of the entries with damage must look right: damage below 100000 (attack +0x28, projectile +0x9C), a ratio of 0
 * to 1 (+0x2C, +0xA0) and a known reaction number. Checked against all 42 fighters' files on disk: only Dio's and
 * Dai's attack files fail, and those still get flattened at their first hit. */
void kd_flatten_all()
{
    if (!kExp) return;   /* experiment */
    int found = 0;
    for (uint32_t base = 0x41000000u; base < 0x42000000u; base += 0x10) {
        const uint32_t cnt = vm_read32(base);
        if (cnt < 10 || cnt > 2000 || vm_read32(base + 4) || vm_read32(base + 8) || vm_read32(base + 12)) continue;
        for (int kind = 0; kind < 2; kind++) {
            const uint32_t stride = kind ? 232u : 0x9Cu, dmg = kind ? 0x9Cu : 0x28u, ratio = kind ? 0xA0u : 0x2Cu, react = kind ? 0xAFu : 0x39u;
            if (kind == 0 && cnt % 10) continue;
            if (base + 0x10u + cnt * stride >= 0x42000000u) continue;
            uint32_t with = 0, bad = 0;
            for (uint32_t k = 0; k < cnt && bad < 200; k++) {
                const uint32_t e = base + 0x10u + k * stride, d = vm_read32(e + dmg);
                if (!d) continue;
                union { uint32_t u; float f; } r; r.u = vm_read32(e + ratio);
                const uint8_t v = vm_read8(e + react);
                if (!(d < 100000u && r.f >= 0.0f && r.f <= 1.0f && (v <= 26 || v == 128 || v == 204 || v == 255))) bad++;
                with++;
            }
            if (with >= (kind ? 5u : 10u) && bad * 100 <= with * 15) { kd_flatten(base, stride, dmg, react); found++; break; }
        }
    }
    std::printf("[training] no knockdowns: %d files found at the fight start\n", found); std::fflush(stdout);
}

/* The projectile file a hit record's row (+0x9C) belongs to: the row count at +0, then 3 zero words. */
uint32_t kd_bullet_file(uint32_t row)
{
    for (uint32_t k = 0; row && k < 1000; k++) {
        const uint32_t base = row - 0x10u - k * 232u, cnt = vm_read32(base);
        if (cnt > k && cnt < 1000 && vm_read32(base + 4) == 0 && vm_read32(base + 8) == 0 && vm_read32(base + 12) == 0) return base;
    }
    return 0;
}

/* KD_DUMP=1 (test only): kd_dump.bin gets the hit fighter's owner object (from -0x400, 0x2400 bytes) and its
 * health object (from -0x400, 0x800 bytes) every 100 ms in a Training fight, and right at each hit. */
volatile uint32_t g_kd_owner = 0, g_kd_obj = 0; volatile unsigned long long g_kd_hit_ms = 0;
void kd_dump(bool at_hit)
{
    static const bool on = exp_env("KD_DUMP") != nullptr;
    if (!on || !g_kd_owner) return;
    static FILE* f = std::fopen("kd_dump.bin", "wb");
    static unsigned long long last = 0;
    const unsigned long long now = GetTickCount64();
    if (!f || (!at_hit && now - last < 100)) return;
    last = now;
    const uint32_t hdr[4] = { (uint32_t)now, at_hit ? 1u : 0u, g_kd_owner, g_kd_obj };
    std::fwrite(hdr, 4, 4, f);
    for (uint32_t k = 0; k < 0x900; k++) { const uint32_t v = vm_read32(g_kd_owner - 0x400 + k * 4); std::fwrite(&v, 4, 1, f); }
    for (uint32_t k = 0; k < 0x200; k++) { const uint32_t v = vm_read32(g_kd_obj - 0x400 + k * 4); std::fwrite(&v, 4, 1, f); }
    std::fflush(f);
}

void bal_hit(uint32_t obj, const uint64_t* gpr, int32_t cur, int32_t rec, int32_t d90, int32_t d94)
{
    FILE* f = bal_file();
    if (!f) return;
    const ppu_context* ctx = reinterpret_cast<const ppu_context*>(
        reinterpret_cast<const char*>(gpr) - offsetof(ppu_context, gpr));
    std::fprintf(f, "%llu hit obj %08X health %d rec %d dmg %d rec_dmg %d r6-10 %08X %08X %08X %08X %08X lr %08X chain",
                 GetTickCount64(), obj, cur, rec, d90, d94, (uint32_t)gpr[6], (uint32_t)gpr[7], (uint32_t)gpr[8],
                 (uint32_t)gpr[9], (uint32_t)gpr[10], (uint32_t)ctx->lr);
    uint32_t sp = (uint32_t)gpr[1];
    for (int i = 0; i < 10 && sp && !(sp & 7) && sp < 0xF0000000u; i++) {
        const uint32_t next = (uint32_t)vm_read64(sp);
        if (!next || next <= sp) break;
        std::fprintf(f, " %08X", (uint32_t)vm_read64(next + 0x10));
        sp = next;
    }
    std::fprintf(f, "\n");
    /* The pending hit records this damage came from (fighter +0x230, 0xB0 each). */
    const uint32_t owner = (uint32_t)gpr[27];   /* func_00082944 keeps the record owner there */
    g_kd_owner = owner; g_kd_obj = obj; g_kd_hit_ms = GetTickCount64();
    const uint32_t pending = vm_read32(owner + 0x22C);
    for (uint32_t i = 0; i < pending && i < 4; i++) {
        std::fprintf(f, "%llu rec %u", GetTickCount64(), i);
        const uint32_t rec = owner + 0x230 + i * 0xB0;
        const uint32_t slot = vm_read32(rec + 0x98);
        for (uint32_t k = 0; slot && k < 800; k++) {
            /* walk back to the file: its first word is the slot count, then zeros */
            const uint32_t base = slot - k * 0x9Cu - 0x10u;
            if (vm_read32(base) == 0x1B8u || (vm_read32(base + 4) == 0 && vm_read32(base + 8) == 0 && vm_read32(base + 12) == 0 &&
                                              vm_read32(base) >= k && vm_read32(base) <= 800 && vm_read32(base) % 10 == 0)) {
                std::fprintf(f, " row %u hit %u file %08X", k / 10, k % 10, base);
                kd_flatten(base, 0x9Cu, 0x28u, 0x39u);
                /* BAL_TEST=<row>,<hit>,<damage>,<gauge>: change one attack slot in memory after the first logged hit */
                /* KD_FLINCH=<n> (test only): after the first logged hit, every slot of that attack file whose reaction
                 * byte (+0x39: 1 flinch, 3 heavy flinch, 6 knocked away) is above n is set to n. */
                /* KD_SETFILE=<file> (test only): on every logged hit, the number in that file (if changed) is written to
                 * the reaction byte of every slot with damage in this attack file, so one run can try each value. */
                if (const char* kf = exp_env("KD_SETFILE")) {
                    static int applied = -1;
                    int v = -1;
                    if (FILE* ff = std::fopen(kf, "r")) { if (std::fscanf(ff, "%d", &v) != 1) v = -1; std::fclose(ff); }
                    if (v >= 0 && v != applied) {
                        applied = v;
                        const uint32_t n = vm_read32(base);
                        for (uint32_t k2 = 0; k2 < n && k2 < 2000; k2++) {
                            const uint32_t s2 = base + 0x10u + k2 * 0x9Cu;
                            if (vm_read32(s2 + 0x28)) vm_write8(s2 + 0x39, (uint8_t)v);
                        }
                        std::fprintf(f, " kd-set %d", v);
                    }
                }
                static bool kd_done = false;
                if (!kd_done) {
                    kd_done = true;
                    if (const char* e = exp_env("KD_FLINCH")) {
                        const int lim = std::atoi(e);
                        const uint32_t n = vm_read32(base);
                        int changed = 0;
                        for (uint32_t k2 = 0; k2 < n && k2 < 2000; k2++) {
                            const uint32_t s2 = base + 0x10u + k2 * 0x9Cu;
                            if ((int)vm_read8(s2 + 0x39) > lim) { vm_write8(s2 + 0x39, (uint8_t)lim); changed++; }
                        }
                        std::fprintf(f, " kd-flinch %d slots", changed);
                    }
                }
                static bool bal_test_done = false;
                if (!bal_test_done) {
                    bal_test_done = true;
                    int r = 0, h = 0, dm = 0, ga = 0;
                    if (const char* e = exp_env("BAL_TEST")) {
                        if (std::sscanf(e, "%d,%d,%d,%d", &r, &h, &dm, &ga) == 4) {
                            const uint32_t s = base + 0x10u + (uint32_t)r * 0x618u + (uint32_t)h * 0x9Cu;
                            vm_write32(s + 0x28, (uint32_t)dm);
                            vm_write16(s + 0x30, (uint16_t)ga);
                            std::fprintf(f, " test-set %08X", s);
                        }
                    }
                }
                break;
            }
        }
        if (const uint32_t bf = kd_bullet_file(vm_read32(rec + 0x9C))) kd_flatten(bf, 232u, 0x9Cu, 0xAFu);
        /* KD_BULLET=<n> (test only): the first projectile hit's file (rows of 232 bytes from +0x10, the row count
         * at +0) gets n in every damaging row's reaction byte, +0xAF (the same numbers as attack slot +0x39). */
        if (const char* kb = exp_env("KD_BULLET")) {
            static bool kb_done = false;
            const uint32_t row = vm_read32(rec + 0x9C);
            if (!kb_done && row) {
                for (uint32_t k = 0; k < 1000; k++) {
                    const uint32_t base = row - 0x10u - k * 232u;
                    const uint32_t cnt = vm_read32(base);
                    if (cnt > k && cnt < 1000 && vm_read32(base + 4) == 0 && vm_read32(base + 8) == 0 && vm_read32(base + 12) == 0) {
                        kb_done = true;
                        int changed = 0;
                        for (uint32_t r = 0; r < cnt; r++) {
                            const uint32_t q = base + 0x10u + r * 232u;
                            if (vm_read32(q + 0x9C)) { vm_write8(q + 0xAF, (uint8_t)std::atoi(kb)); changed++; }
                        }
                        std::fprintf(f, " kd-bullet file %08X row %u, %d rows", base, k, changed);
                        break;
                    }
                }
            }
        }
        const uint32_t mod = vm_read32(rec + 0x94);
        if (mod) std::fprintf(f, " mod %08X %08X %08X %08X", vm_read32(mod), vm_read32(mod + 4), vm_read32(mod + 8), vm_read32(mod + 12));
        for (uint32_t o = 0; o < 0xB0; o += 4) std::fprintf(f, " %08X", vm_read32(rec + o));
        std::fprintf(f, "\n");
    }
    std::fflush(f);
    kd_dump(true);
}

void bal_note_fighter(uint32_t obj)
{
    for (int i = 0; i < g_bal_nobj; i++) if (g_bal_obj[i] == obj) return;
    if (g_bal_nobj >= 8) return;
    g_bal_obj[g_bal_nobj++] = obj;
    if (FILE* f = bal_file()) {
        std::fprintf(f, "%llu fighter %08X stats", GetTickCount64(), obj);
        for (uint32_t o = 0x90; o <= 0xA4; o += 4) std::fprintf(f, " %d", (int32_t)vm_read32(obj + o));
        std::fprintf(f, "\n");
        std::fflush(f);
    }
}

void act_window(uint16_t pressed);

/* Once per pad poll in Training. */
void bal_tick(uint16_t buttons, uint16_t lx, uint16_t ly)
{
    /* KO_TEST_MAX=<n>: test only. Change the 3 KOs held next to each KO counter (addresses from fight ko4). */
    static int ko_max = -2;
    if (ko_max == -2) { const char* e = exp_env("KO_TEST_MAX"); ko_max = e ? std::atoi(e) : -1; }
    if (ko_max > 0 && training_fight_scene()) {
        for (uint32_t ea : { 0x490238E4u, 0x492D1F20u }) if (vm_read32(ea) == 3u) vm_write32(ea, (uint32_t)ko_max);
    }
    /* The fighter list lives only as long as the fight: it is cleared once the fight HUD has gone, with or without the
     * balance log (release builds have none, and the list used to be cleared only on the log's fight-end line, so
     * Unlimited Stamina kept writing into the freed fighter objects after Return to character select). Clearing on
     * every tick outside a fight also covers leaving Training from its pause menu. The HUD's health getter notes the
     * fighters again on the next frame of a fight. */
    if (!training_fight_scene()) g_bal_nobj = 0;
    FILE* f = bal_file();
    if (!f) return;
    const unsigned long long now = GetTickCount64();
    static bool in_fight_log = false;
    const bool fight = training_fight_scene();
    /* ICALL_OFF_IN_FIGHT: test only, for the freeze: removes the indirect-call hook once a fight is on. */
    if (fight && g_ppu_icall_hook && exp_env("ICALL_OFF_IN_FIGHT")) {
        static unsigned long long since = 0;
        if (!since) since = now;
        else if (now - since > 15000) { g_ppu_icall_hook = nullptr; std::fprintf(f, "%llu icall hook off\n", now); std::fflush(f); }
    }
    if (fight != in_fight_log) {
        in_fight_log = fight;
        std::fprintf(f, "%llu %s step %u setup", now, fight ? "fight-start" : "fight-end", vm_read32(0x0094DEC4u));
        for (int k = 0; k < 6; k++) std::fprintf(f, " %d/%d", (int32_t)vm_read32(setup_field(k, 0x08)), (int32_t)vm_read32(setup_field(k, 0x0C)));
        std::fprintf(f, "\n");
        if (!fight) g_bal_nobj = 0;
    }
    if (!fight) return;
    static uint16_t prev = 0;
    const int dx = lx < 64 ? -1 : lx > 192 ? 1 : 0, dy = ly < 64 ? -1 : ly > 192 ? 1 : 0;
    static int pdx = 0, pdy = 0;
    if (buttons != prev || dx != pdx || dy != pdy) {
        act_window((uint16_t)(buttons & ~prev));
        prev = buttons; pdx = dx; pdy = dy;
        std::fprintf(f, "%llu pad %04X stick %d %d\n", now, buttons, dx, dy);
    }
    static unsigned long long last = 0;
    static uint32_t seen[8][6];
    if (now - last >= 200) {
        last = now;
        for (int i = 0; i < g_bal_nobj; i++) {
            uint32_t v[6]; bool changed = false;
            for (int j = 0; j < 6; j++) {
                v[j] = vm_read32(g_bal_obj[i] + 0x90 + 4u * j);
                if (v[j] != seen[i][j]) changed = true;
                seen[i][j] = v[j];
            }
            if (changed) std::fprintf(f, "%llu stats %08X %d %d %d %d %d %d\n", now, g_bal_obj[i], (int32_t)v[0], (int32_t)v[1],
                                      (int32_t)v[2], (int32_t)v[3], (int32_t)v[4], (int32_t)v[5]);
        }
    }
    std::fflush(f);
}

/* Balance log: every state a fighter enters (its action and mode, from the .ocm action
 * list) and every motion started. With the hit, pad and stats lines this is the whole
 * record of what a fighter did in Training; tools/balance/act_read.py prints it. */
void bal_action(uint32_t state)
{
    FILE* f = bal_file();
    if (!f) return;
    const uint32_t e = vm_read32(state + 0x34);
    if (!e) return;
    std::fprintf(f, "%llu act slot %u action %u mode %u\n", GetTickCount64(), vm_read32(state + 4), vm_read32(e), vm_read32(e + 4));
    std::fflush(f);
}

void bal_motion(uint32_t obj, uint32_t motion, uint32_t action)
{
    static uint32_t seen_obj[8], seen_motion[8];
    int i = 0;
    for (; i < 8; i++) if (seen_obj[i] == obj || !seen_obj[i]) break;
    if (i == 8) return;
    if (seen_obj[i] == obj && seen_motion[i] == motion) return;
    seen_obj[i] = obj; seen_motion[i] = motion;
    FILE* f = bal_file();
    if (!f) return;
    std::fprintf(f, "%llu mot obj %08X motion %u action %u\n", GetTickCount64(), obj, motion, action);
    std::fflush(f);
}

/* ACT_TRACE=1 (test only, act_trace.txt): after each new P1 button press in a fight,
 * the first time each indirect call target + caller is seen in the next 700 ms, so a
 * move that starts can be compared with one that does not. */
std::mutex g_act_mu;
FILE* g_act = nullptr;
std::unordered_map<uint64_t, int>* g_act_seen = nullptr;
volatile unsigned long long g_act_start = 0;

void act_window(uint16_t pressed)
{
    if (!kExp) return;   /* experiment */
    static const bool on = exp_env("ACT_TRACE") != nullptr;
    if (!on || !pressed) return;
    std::lock_guard<std::mutex> lk(g_act_mu);
    if (!g_act) g_act = std::fopen("act_trace.txt", "w");
    if (!g_act) return;
    if (!g_act_seen) g_act_seen = new std::unordered_map<uint64_t, int>();
    g_act_seen->clear();
    g_act_start = GetTickCount64();
    std::fprintf(g_act, "== %llu press %04X\n", g_act_start, pressed);
    std::fflush(g_act);
}

void act_note(uint32_t target, const uint64_t* gpr)
{
    if (!kExp) return;   /* experiment */
    if (!g_act_start) return;
    const unsigned long long now = GetTickCount64();
    if (now - g_act_start > 700) return;
    const ppu_context* ctx = reinterpret_cast<const ppu_context*>(
        reinterpret_cast<const char*>(gpr) - offsetof(ppu_context, gpr));
    const uint32_t lr = (uint32_t)ctx->lr, r3 = (uint32_t)gpr[3];
    std::lock_guard<std::mutex> lk(g_act_mu);
    if (!g_act || !g_act_seen) return;
    if (target == 0x0007A4D4u) {   /* the action chooser's messages: +8 type, +0x14 the request */
        const uint32_t m = (uint32_t)gpr[4], req = vm_read32(m + 0x14);
        std::fprintf(g_act, "%4llu msg r3 %08X type %u +14 %08X", now - g_act_start, r3, vm_read32(m + 8), req);
        if (req >= 0x10000u && req < 0xF0000000u && !(req & 3))
            for (uint32_t o = 0; o < 0x20; o += 4) std::fprintf(g_act, " %08X", vm_read32(req + o));
        std::fprintf(g_act, " chain");
        uint32_t sp2 = (uint32_t)gpr[1];
        for (int i = 0; i < 8 && sp2 && !(sp2 & 7) && sp2 < 0xF0000000u; i++) {
            const uint32_t next = (uint32_t)vm_read64(sp2);
            if (!next || next <= sp2) break;
            std::fprintf(g_act, " %08X", (uint32_t)vm_read64(next + 0x10));
            sp2 = next;
        }
        std::fprintf(g_act, "\n");
    }
    int& seen = (*g_act_seen)[((uint64_t)target << 32) | lr];
    if (seen++) return;
    std::fprintf(g_act, "%4llu t %08X lr %08X r3 %08X vt %08X r4 %08X r5 %08X chain", now - g_act_start, target, lr, r3,
                 (r3 && r3 < 0xF0000000u) ? vm_read32(r3) : 0u, (uint32_t)gpr[4], (uint32_t)gpr[5]);
    uint32_t sp = (uint32_t)gpr[1];
    for (int i = 0; i < 5 && sp && !(sp & 7) && sp < 0xF0000000u; i++) {
        const uint32_t next = (uint32_t)vm_read64(sp);
        if (!next || next <= sp) break;
        std::fprintf(g_act, " %08X", (uint32_t)vm_read64(next + 0x10));
        sp = next;
    }
    std::fprintf(g_act, "\n");
}

/* ACT_SWAP=<file> (test only): when P1 enters the state for action 88 (Circle), start the
 * action numbered in that file instead, so any action can be reached with one button.
 * The state object (vtable 0x00873C60) holds its entry of the .ocm action list at +0x34:
 * the first word is the action. */
void act_swap(uint32_t state)
{
    if (!kExp) return;   /* experiment */
    static const char* path = exp_env("ACT_SWAP");
    static uint32_t entry = 0;
    if (!path) return;
    const uint32_t e = vm_read32(state + 0x34);
    if (!entry && e && vm_read32(state + 4) == 0 && vm_read32(e) == 88u) entry = e;
    if (!entry || e != entry) return;
    int to = 0;
    if (FILE* f = std::fopen(path, "r")) { if (std::fscanf(f, "%d", &to) != 1) to = 0; std::fclose(f); }
    if (to <= 0) return;
    vm_write32(entry, (uint32_t)to);
    if (FILE* f = bal_file()) { std::fprintf(f, "%llu act-swap %d\n", GetTickCount64(), to); std::fflush(f); }
}

/* The pads seen in this fight and the training dummy's (reset between fights). */
uint32_t g_pads[8]; int g_npads = 0;
uint32_t g_dummy_pads[4]; int g_ndummy = 0;
uint32_t g_undummied[4]; uint32_t g_undummied_v18[4], g_undummied_v1fc[4]; int g_nundummied = 0;   /* GT0 review G2: pads jsp_tr_undummy handed back */

/* Pause menu (object with vtable 0x00876710). Its tables are the entries of an STPK the parent
 * object (+4) holds; 0x00498D48 finds one as pack + the offset in entry N. A table is a count at +0,
 * then 0x4C-byte rows from +0x10: +0 type (0 root, 1 title, 2 row), +4 text number in the V_Pause pack,
 * +8 next, +0x48 flags (bit 2: selected at the start). Next of 0x54 or less opens that table in place
 * (Restart's Yes/No), 94 goes back, others are handed to the game (93 Skill table).
 * The object keeps a stack of 0x58-byte levels from +0x3C: +0x3AC depth, level +4 selected row.
 * In Training, table 3 gets one more row and opens table 12, an empty slot pointed at our own table.
 * Our copies sit at the top of the heap; outside Training the entries go back. */
const uint32_t k_pause_vt = 0x00876710u, k_pause_copy = 0x4B8FF000u, k_pause_row = 0x4Cu;
const uint32_t k_stpk = 0x5354504Bu;
const uint32_t k_table_pause = 3, k_table_settings = 12, k_next_back = 94;
uint32_t g_pause_obj = 0;
unsigned long long g_pause_ms = 0;
uint32_t g_pause_offset = 0, g_settings_offset = 0;   /* the two entries' original offsets */

void pause_set_text(uint32_t pack, uint32_t index, const char* text);

/* Training settings. Text slots are replay and world map texts this mode never shows.
 * To add a setting, add a line here. */
bool g_set_stamina = false;
bool g_set_freecam = false;
bool g_set_groupcam = (kExp && env_on("GROUPCAM_TEST"));   /* GROUPCAM_TEST=1 (test only): on from the start */
bool g_set_turnbased = false;
uint32_t g_tb_bar0 = 0;    /* the first gauge over a character; they are 0x480 apart and the second is the partner's (pd4) */
uint32_t g_tb_gauge = 0;   /* P1's health bar widget; its state leaves 0 once "Fight" has gone */
bool g_tb_mode = false, g_tb_ready = false;   /* the Turn-based row of Training's list, and its fight has begun */
bool g_tb_running = false;
struct PauseSetting { const char* name; bool* on; uint32_t text; };
const PauseSetting k_settings[] = {
    { "Unlimited Stamina", &g_set_stamina, 15 },
    { "Free Camera", &g_set_freecam, 18 },
    { "Hide HUD", &g_set_hidehud, 25 },   /* 25 "Return to the battle replay menu?"; 21 was the title of Restart's Yes/No box (the maintainer 11-13) */
#if JSP_EXPERIMENTS
    { "Group Camera", &g_set_groupcam, 23 },
#endif
};
const int k_setting_count = (int)(sizeof k_settings / sizeof k_settings[0]);
const uint32_t k_text_row = 12, k_text_back = 13;
const uint32_t k_copy_settings = k_pause_copy + 0x400u;
uint32_t g_pause_texts = 0;
/* Extra rows from feat_training_opts.cpp: each borrows a text slot this menu never shows and, because those slots are
 * small (26-74 bytes), the slot's entry is pointed at a 0x80-byte text buffer of ours after the tables. */
const uint32_t k_extra_slots[8] = { 4, 5, 6, 7, 11, 14, 17, 19 };
const uint32_t k_extra_text = k_pause_copy + 0x900u, k_extra_text_size = 0x80u;
int extra_rows() { const int n = train_opt_count ? train_opt_count() : 0; return n < 0 ? 0 : n > 8 ? 8 : n; }
void pause_extra_text(int i)
{
    if (!train_opt_line || i < 0 || i >= extra_rows()) return;
    const uint32_t pack = g_pause_texts, slot = k_extra_slots[i];
    if (vm_read32(pack) != k_stpk || slot >= vm_read32(pack + 8)) return;
    const uint32_t entry = pack + 16 + slot * 48, buf = k_extra_text + (uint32_t)i * k_extra_text_size;
    if (pack + vm_read32(entry) != buf) {
        vm_write32(buf, 0xFFFE0000u);   /* the BOM FF FE, then an empty text */
        vm_write32(entry, buf - pack); vm_write32(entry + 4, k_extra_text_size);
    }
    pause_set_text(pack, slot, train_opt_line(i));
}

void pause_setting_text(const PauseSetting& st)
{
    char line[64];
    std::snprintf(line, sizeof line, "%s: %s", st.name, *st.on ? "On" : "Off");
    pause_set_text(g_pause_texts, st.text, line);
}

/* The pack can be loaded again for a new fight, so this runs at every open. */
uint32_t pause_find_pack(uint32_t parent)
{
    for (uint32_t o = 0x0C; o <= 0x34; o += 4) {
        const uint32_t pack = vm_read32(parent + o);
        if (pack < 0x10000u || pack >= 0xF0000000u || (pack & 3) || vm_read32(pack) != k_stpk) continue;
        if (k_table_settings >= vm_read32(pack + 8) || k_table_pause >= vm_read32(pack + 8)) continue;
        const uint32_t table = pack + vm_read32(pack + 16 + k_table_pause * 48);
        if (table == k_pause_copy || (vm_read32(table) == 6 && vm_read32(table + 0x10 + k_pause_row) == 2)) return pack;
    }
    return 0;
}

void pause_open(uint64_t* gpr)
{
    const uint32_t obj = (uint32_t)gpr[3], kind = (uint32_t)gpr[4], parent = vm_read32(obj + 4);
    const uint32_t pack = pause_find_pack(parent);
    if (!pack) return;
    const uint32_t entry = pack + 16 + k_table_pause * 48, entry2 = pack + 16 + k_table_settings * 48;
    const uint32_t table = pack + vm_read32(entry);
    const bool ours = table == k_pause_copy;
    if (!training_active() || kind != k_table_pause || (train_menu_on && train_menu_on())) {   /* the two-window menu: the game's pause menu stays as it is, hidden under it */
        if (ours) { vm_write32(entry, g_pause_offset); vm_write32(entry2, g_settings_offset); }
        return;
    }
    if (!ours) {
        /* the pause menu with one more row */
        const uint32_t rows = vm_read32(table);
        const uint32_t size = 0x10u + rows * k_pause_row;
        for (uint32_t i = 0; i < size; i += 4) vm_write32(k_pause_copy + i, vm_read32(table + i));
        const uint32_t last = k_pause_copy + 0x10u + (rows - 1) * k_pause_row, added = last + k_pause_row;
        for (uint32_t i = 0; i < k_pause_row; i += 4) vm_write32(added + i, vm_read32(last + i));
        vm_write32(added + 4, k_text_row);
        vm_write32(added + 8, k_table_settings);
        vm_write32(k_pause_copy, rows + 1);
        /* Training settings, built from the Yes/No box: a title, one row per setting, then Back */
        const uint32_t box = pack + vm_read32(pack + 16 + 23 * 48);   /* Restart's Yes/No */
        const uint32_t set_rows = 2u + (uint32_t)k_setting_count + (uint32_t)extra_rows();
        for (uint32_t i = 0; i < 0x10u + k_pause_row; i += 4) vm_write32(k_copy_settings + i, vm_read32(box + i));
        vm_write32(k_copy_settings, set_rows);
        vm_write32(k_copy_settings + 0x10u + 4, k_text_row);
        const uint32_t no_row = box + 0x10u + 2 * k_pause_row;
        for (uint32_t r = 1; r < set_rows; r++) {
            const uint32_t to = k_copy_settings + 0x10u + r * k_pause_row;
            for (uint32_t i = 0; i < k_pause_row; i += 4) vm_write32(to + i, vm_read32(no_row + i));
            const bool back = r == set_rows - 1;
            vm_write32(to + 4, back ? k_text_back : (int)r - 1 < k_setting_count ? k_settings[r - 1].text : k_extra_slots[(int)r - 1 - k_setting_count]);
            vm_write32(to + 8, k_next_back);
            vm_write32(to + 0x48, r == 1 ? 5u : 1u);
        }
        /* A text slot the settings borrow must not be one this menu shows itself: said in the log if the pause menu
         * or a box it opens uses one (Hide HUD sat on 21, the title of Restart's Yes/No box, until 11-13). */
        for (uint32_t r = 0; r < rows; r++) {
            const uint32_t row = table + 0x10u + r * k_pause_row, next = vm_read32(row + 8);
            const bool isbox = r > 0 && next > 0 && next <= 0x54u && next < vm_read32(pack + 8) && next != k_table_settings;
            const uint32_t sub = isbox ? pack + vm_read32(pack + 16 + next * 48) : 0, n = isbox ? vm_read32(sub) : 1;
            for (uint32_t q = 0; q < n && q < 16; q++) {
                const uint32_t tx = isbox ? vm_read32(sub + 0x10u + q * k_pause_row + 4) : vm_read32(row + 4);
                bool clash = tx == k_text_row || tx == k_text_back;
                for (const PauseSetting& st : k_settings) clash = clash || st.text == tx;
                if (clash) std::printf("[pause] WARNING: text slot %u is borrowed by Training settings, but %s %u shows it\n", tx, isbox ? "the box table" : "the pause menu row", isbox ? next : r);
            }
        }
        g_pause_offset = vm_read32(entry); g_settings_offset = vm_read32(entry2);
        vm_write32(entry, k_pause_copy - pack);
        vm_write32(entry2, k_copy_settings - pack);
        std::printf("[pause] Training rows added: table %08X pack %08X\n", table, pack);
        std::fflush(stdout);
    }
    g_pause_texts = vm_read32(parent + 0x10);
    pause_set_text(g_pause_texts, k_text_row, "Training settings");
    pause_set_text(g_pause_texts, k_text_back, "Back");
    for (const PauseSetting& st : k_settings) pause_setting_text(st);
    for (int i = 0; i < extra_rows(); i++) pause_extra_text(i);
}

/* Replaces a text in the V_Pause pack (STPK, held at object +0x38) in memory. UTF-16 little-endian after a BOM. */
void pause_set_text(uint32_t pack, uint32_t index, const char* text)
{
    if (vm_read32(pack) != k_stpk || index >= vm_read32(pack + 8)) return;
    const uint32_t entry = pack + 16 + index * 48;
    const uint32_t at = pack + vm_read32(entry), size = vm_read32(entry + 4);
    uint32_t i = 2;
    auto put = [&](uint32_t where, uint8_t v) {
        const uint32_t w = where & ~3u; const int sh = (3 - (int)(where & 3)) * 8;
        vm_write32(w, (vm_read32(w) & ~(0xFFu << sh)) | ((uint32_t)v << sh));
    };
    for (const char* c = text; *c && i + 4 <= size; c++, i += 2) { put(at + i, (uint8_t)*c); put(at + i + 1, 0); }
    put(at + i, 0); put(at + i + 1, 0);
}

bool pause_up()
{
    return g_pause_obj && GetTickCount64() - g_pause_ms < 200;
}

/* In Training settings, Cross on a setting flips it and the game doesn't see the press.
 * Back and everything else is the game's own menu. */
void pause_tick(uint16_t* b)
{
    const uint16_t CROSS = 0x4000;
    static uint16_t prev = 0;
    const uint16_t cur = *b, pressed = (uint16_t)(cur & ~prev);
    prev = cur;
    if (!pause_up() || vm_read32(g_pause_obj + 0x30) != k_copy_settings) return;
    const uint32_t depth = vm_read32(g_pause_obj + 0x3AC);
    const int i = (int)vm_read32(g_pause_obj + 0x3C + depth * 0x58 + 4) - 1;
    if (i >= k_setting_count && i < k_setting_count + extra_rows() && (cur & CROSS)) {   /* a row of feat_training_opts.cpp */
        if ((pressed & CROSS) && train_opt_press) {
            train_opt_press(i - k_setting_count);
            for (int k = 0; k < extra_rows(); k++) pause_extra_text(k);
        }
        *b = (uint16_t)(cur & ~CROSS);
        return;
    }
    if (i < 0 || i >= k_setting_count || !(cur & CROSS)) return;
    if (pressed & CROSS) {
        *k_settings[i].on = !*k_settings[i].on;
        pause_setting_text(k_settings[i]);
        std::printf("[pause] %s %s\n", k_settings[i].name, *k_settings[i].on ? "on" : "off");
        std::fflush(stdout);
    }
    *b = (uint16_t)(cur & ~CROSS);
}

/* What the settings do, on every pad read. */
/* Free camera (Training setting). Each fighter has a camera object, vtable 0x00874DF8: +0x10 the view
 * matrix, +0x50 its inverse (rows: right, up, the way it looks, position), +0x90 the position again. 0x0006FF10
 * steers it each frame, and with that call skipped the game leaves it alone. While the setting is on, the
 * pad moves the camera and the fighters see nothing pressed except Start, which opens the pause menu.
 * Left stick moves, right stick looks, L1 and R1 go down and up, Cross held is faster. */
const uint32_t k_cam_vt = 0x00874DF8u, k_cam_update = 0x0006FF10u;
struct FreeCamObj { uint32_t obj; unsigned long long ms; };
FreeCamObj g_cam_objs[8];
bool g_cam_running = false;
float g_cam_pos[3], g_cam_yaw, g_cam_pitch;
uint16_t g_cam_rx = 128, g_cam_ry = 128;

void freecam_note(uint32_t obj)
{
    const unsigned long long now = GetTickCount64();
    int slot = 0;
    for (int i = 0; i < 8; i++) {
        if (g_cam_objs[i].obj == obj) { slot = i; break; }
        if (g_cam_objs[i].ms < g_cam_objs[slot].ms) slot = i;
    }
    g_cam_objs[slot].obj = obj; g_cam_objs[slot].ms = now;
}

void cam_put(uint32_t ea, float v) { union { float f; uint32_t u; } c; c.f = v; vm_write32(ea, c.u); }
float cam_get(uint32_t ea) { union { float f; uint32_t u; } c; c.u = vm_read32(ea); return c.f; }

void freecam_rstick(uint32_t port, uint16_t* rx, uint16_t* ry)
{
    if (port != 0) { if (g_set_freecam && training_active() && !pause_up()) { *rx = 128; *ry = 128; } return; }
    g_cam_rx = *rx; g_cam_ry = *ry;
    if ((g_set_freecam || g_set_groupcam) && training_active() && !pause_up()) { *rx = 128; *ry = 128; }   /* Group Camera: the right stick doesn't turn it */
}

void freecam_write()
{
    const float sy = std::sin(g_cam_yaw), cy = std::cos(g_cam_yaw), sp = std::sin(g_cam_pitch), cp = std::cos(g_cam_pitch);
    const float f[3] = { sy * cp, sp, cy * cp };   /* the way it looks: the third row, not its negative */
    const float r[3] = { cy, 0.0f, -sy };
    const float u[3] = { f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0] };
    const float* p = g_cam_pos;
    const unsigned long long now = GetTickCount64();
    for (const FreeCamObj& c : g_cam_objs) {
        if (!c.obj || now - c.ms > 500 || vm_read32(c.obj) != k_cam_vt) continue;
        const uint32_t o = c.obj;
        const float world[16] = { r[0], r[1], r[2], 0, u[0], u[1], u[2], 0, f[0], f[1], f[2], 0, p[0], p[1], p[2], 1 };
        const float view[16] = { r[0], u[0], f[0], 0, r[1], u[1], f[1], 0, r[2], u[2], f[2], 0,
                                 -(p[0] * r[0] + p[1] * r[1] + p[2] * r[2]), -(p[0] * u[0] + p[1] * u[1] + p[2] * u[2]),
                                 -(p[0] * f[0] + p[1] * f[1] + p[2] * f[2]), 1 };
        for (int i = 0; i < 16; i++) { cam_put(o + 0x10 + i * 4, view[i]); cam_put(o + 0x50 + i * 4, world[i]); }
        for (int i = 0; i < 4; i++) cam_put(o + 0x90 + i * 4, i < 3 ? p[i] : 1.0f);
    }
}

void freecam_tick(uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (!g_set_freecam) { g_cam_running = false; return; }
    /* Only in a fight: after Re-select the setting stayed on and kept every button but Start on the character
     * select, so the next match could not be started (the maintainer 11-09). */
    if (!training_fight_scene()) { g_cam_running = false; return; }
    if (pause_up()) return;
    const uint16_t START = 0x0008, CROSS = 0x4000, L1 = 0x0400, R1 = 0x0800;
    const uint16_t held = *b; const int mx = *lx - 128, my = *ly - 128;
    *b = (uint16_t)(held & START); *lx = 128; *ly = 128;
    /* The player's camera is the first one made in the fight, so the lowest address */
    uint32_t first = 0;
    const unsigned long long now = GetTickCount64();
    for (const FreeCamObj& c : g_cam_objs) if (c.obj && now - c.ms <= 500 && (!first || c.obj < first)) first = c.obj;
    if (!first) return;
    if (!g_cam_running) {
        g_cam_running = true;
        for (int i = 0; i < 3; i++) g_cam_pos[i] = cam_get(first + 0x80 + i * 4);
        const float fx = cam_get(first + 0x70), fy = cam_get(first + 0x74), fz = cam_get(first + 0x78);
        g_cam_yaw = std::atan2(fx, fz); g_cam_pitch = std::asin(fy < -1.0f ? -1.0f : fy > 1.0f ? 1.0f : fy);
        std::printf("[freecam] on at %.2f %.2f %.2f yaw %.2f pitch %.2f\n", g_cam_pos[0], g_cam_pos[1], g_cam_pos[2], g_cam_yaw, g_cam_pitch);
        std::fflush(stdout);
    }
    const auto axis = [](int v) { return (v > -24 && v < 24) ? 0.0f : v / 128.0f; };
    const float mv = (held & CROSS) ? 0.5f : 0.15f, turn = 0.03f;
    g_cam_yaw += axis(g_cam_rx - 128) * turn;
    g_cam_pitch -= axis(g_cam_ry - 128) * turn;
    if (g_cam_pitch > 1.5f) g_cam_pitch = 1.5f;
    if (g_cam_pitch < -1.5f) g_cam_pitch = -1.5f;
    const float sy = std::sin(g_cam_yaw), cy = std::cos(g_cam_yaw), cp = std::cos(g_cam_pitch), sp = std::sin(g_cam_pitch);
    const float go = -axis(my) * mv, side = axis(mx) * mv;
    g_cam_pos[0] += sy * cp * go + cy * side;
    g_cam_pos[1] += sp * go;
    g_cam_pos[2] += cy * cp * go - sy * side;
    if (held & R1) g_cam_pos[1] += mv;
    if (held & L1) g_cam_pos[1] -= mv;
    freecam_write();
}

/* Turn-based: a row above 1 Player in Training's list. Everything else is 1 Player until the fight, on Namek.
 * Neither fighter sees the controller. The menu takes Up, Down and Cross; a command goes in as button presses
 * through the fighter's own port, because a fighter's presses are read straight from its pad object
 * (0x0009D214), past the virtual getters. The opponent reads port 1, which this mode asks to exist.
 * A fighter's place is 0x70 before its health object: x, y, z, and a copy 0x10 later (pos2). */
const uint16_t k_tb_square = 0x8000, k_tb_r1 = 0x0800;   /* Square is atk_1, the normal attack */
const float k_tb_support_back = 0.6f, k_tb_support_left = 2.6f;
const float k_tb_apart = 8.0f, k_tb_reach = 2.6f, k_tb_home = 0.5f, k_tb_tilt = 1.0f;
enum TbState { TB_MENU, TB_APPROACH, TB_TAP, TB_WAIT, TB_RETURN, TB_FACE, TB_GUARD };
uint16_t g_tb_buttons[2];
uint16_t g_tb_lx[2] = { 128, 128 }, g_tb_ly[2] = { 128, 128 };
bool g_tb_guard[2];
unsigned long long g_tb_last_act = 0;
TbState g_tb_state = TB_MENU;
int g_tb_turn = 0, g_tb_row = 0, g_tb_ticks = 0;
volatile unsigned g_tb_gen = 1;     /* changes when the menu picture has to be redrawn */
volatile bool g_tb_show = false;

/* A fighter's camera holds that fighter's place at +0xA0, and its right and look rows at +0x50 and +0x70.
 * The lowest address is P1's. */
uint32_t g_tb_cam[3];

/* The Support standing on the map is Player 1's partner: slot 1 takes part. Its objects are made between P1's and
 * the opponent's (pc2). */
bool tb_has_partner() { return vm_read32(setup_field(1, 0x08)) != 2; }

/* The n lowest addresses, in order */
int tb_lowest(uint32_t a, uint32_t* low, int n, int have)
{
    for (int i = 0; i < have; i++) if (low[i] == a) return have;
    int i = have < n ? have++ : n;
    if (i == n && a >= low[n - 1]) return have;
    if (i == n) i = n - 1;
    while (i > 0 && low[i - 1] > a) { low[i] = low[i - 1]; i--; }
    low[i] = a;
    return have;
}

/* who: 0 P1, 1 the opponent, 2 the partner */
uint32_t tb_camera(int who)
{
    if (g_tb_cam[who] && vm_read32(g_tb_cam[who]) == k_cam_vt) return g_tb_cam[who];
    const int n = tb_has_partner() ? 3 : 2;
    uint32_t cams[3] = { 0, 0, 0 };
    int have = 0;
    const unsigned long long now = GetTickCount64();
    for (const FreeCamObj& c : g_cam_objs) {
        if (!c.obj || now - c.ms > 500) continue;
        have = tb_lowest(c.obj, cams, n, have);
    }
    if (have < n) return 0;
    /* taken once, before anything else gets a camera */
    g_tb_cam[0] = cams[0]; g_tb_cam[1] = cams[n - 1]; g_tb_cam[2] = n == 3 ? cams[1] : 0;
    return g_tb_cam[who];
}

/* A fighter's place is x, y, z, 1 twice over. It sits 0x70 before the health object on a fighter with no AI
 * and up to about 0x3000 before it on a CPU, varying by fighter (rn1, cc2), so it is looked for before the health
 * object, matching the camera's +0xA0. */
uint32_t g_tb_place[3];

uint32_t tb_find_place(uint32_t health, uint32_t cam)
{
    const float cx = cam_get(cam + 0xA0), cz = cam_get(cam + 0xA8);
    uint32_t best = 0, best_d = 0xFFFFFFFFu;
    for (uint32_t ea = health - 0x20000; ea < health; ea += 0x10) {   /* always before it; copies after it don't move the fighter (cc2) */
        if (vm_read32(ea + 0xC) != 0x3F800000u || vm_read32(ea + 0x1C) != 0x3F800000u) continue;
        const float x = cam_get(ea), y = cam_get(ea + 4), z = cam_get(ea + 8);
        if (std::fabs(x - cx) > 2.0f || std::fabs(z - cz) > 2.0f || std::fabs(y) > 60.0f) continue;
        if (std::fabs(x - cam_get(ea + 0x10)) > 0.5f || std::fabs(z - cam_get(ea + 0x18)) > 0.5f) continue;
        const uint32_t d = health - ea;
        if (d < best_d) { best_d = d; best = ea; }
    }
    return best;
}

/* Group camera (Training setting, the maintainer 11-05): the camera keeps every fighter in view by itself, closer when they
 * are together and further back when they spread out. The right stick does nothing to it. It sits behind Player 1
 * and a little to the side (the side it is already on, so it never swings over), high up and looking down at the
 * fighters' middle, which keeps it above most walls, and glides there.
 * Tries that didn't work: a camera straight from the side went into walls and scenery when far out (gc1); moving the
 * game's own camera back after it had steered froze it, because the game's steering doesn't leave its result in the
 * matrices at that point (gc5-gc8).
 * Each fighter's place is found once per fight like Turn-based does (tb_find_place, from its camera's +0xA0 while
 * the game still steers); until then, and when a place stops making sense, the game's own camera stays. While it
 * runs, 0x0006FF10 (the game's steering) is skipped for every fighter camera and they are all written the same. */
uint32_t g_gc_place[8];
int g_gc_n = 0;
bool g_gc_ready = false;
float g_gc_pos[3], g_gc_look[3];
unsigned long long g_gc_seen = 0, g_gc_fight_t0 = 0, g_gc_t = 0;
bool g_gc_have = false;
float g_gc_fp[8][3]; int g_gc_np = 0;   /* the fighters' places as of the last poll, for gc_cutout */

/* See-through scenery for the Group Camera (the maintainer 11-05: "make assets fade out when the camera moves behind them,
 * unless a fighter is on it"): the toolkit backend asks once a frame (g_rsx_cutout) where the fighters are, and
 * dithers away scene pixels of anything that isn't skinned (not a fighter) that is nearer the camera than a fighter,
 * inside an oval around that fighter. The floor under them is behind or level with them, so it stays.
 * Screen place from this camera with the game's 50 degree view (camera +0x1C0) at 16:9; oval from the feet to a
 * little over the head. GROUPCAM_SEE=0 turns it off. */
extern "C" int (*g_rsx_cutout)(float* out);   /* rsx_d3d12_backend.c */
int gc_cutout(float* out)
{
    if (!kExp) return 0;   /* experiment */
    static const bool off = exp_env("GROUPCAM_SEE") && exp_env("GROUPCAM_SEE")[0] == '0';
    if (off || !g_set_groupcam || !g_gc_have || !training_active() || pause_up()) return 0;
    float f[3] = { g_gc_look[0] - g_gc_pos[0], g_gc_look[1] - g_gc_pos[1], g_gc_look[2] - g_gc_pos[2] };
    const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (fl < 0.001f) return 0;
    for (int i = 0; i < 3; i++) f[i] /= fl;
    const float yaw = std::atan2(f[0], f[2]);
    const float r[3] = { std::cos(yaw), 0.0f, -std::sin(yaw) };
    const float u[3] = { f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0] };
    const float coty = 1.0f / std::tan(0.8727f * 0.5f), cotx = coty / 1.7778f;
    int n = 0;
    for (int k = 0; k < g_gc_np && n < 4; k++) {
        const float v[3] = { g_gc_fp[k][0] - g_gc_pos[0], g_gc_fp[k][1] + 1.0f - g_gc_pos[1], g_gc_fp[k][2] - g_gc_pos[2] };
        const float z = v[0] * f[0] + v[1] * f[1] + v[2] * f[2];
        if (z < 1.0f) continue;
        const float x = v[0] * r[0] + v[1] * r[1] + v[2] * r[2], y = v[0] * u[0] + v[1] * u[1] + v[2] * u[2];
        out[n * 4 + 0] = x * cotx / z;
        out[n * 4 + 1] = y * coty / z;
        out[n * 4 + 2] = 2.0f * coty / z;   /* half height: 2 units */
        out[n * 4 + 3] = z;
        n++;
    }
    return n;
}

/* Places of all fighters: health objects and fighter cameras paired in address order (each fighter's objects are made
 * together, P1's first). */
bool gc_find_places()
{
    if (!kExp) return false;   /* experiment */
    uint32_t cams[8]; int nc = 0;
    const unsigned long long now = GetTickCount64();
    for (const FreeCamObj& c : g_cam_objs) if (c.obj && now - c.ms <= 500 && vm_read32(c.obj) == k_cam_vt) nc = tb_lowest(c.obj, cams, 8, nc);
    uint32_t hs[8]; int nh = 0;
    for (int i = 0; i < g_bal_nobj; i++) nh = tb_lowest(g_bal_obj[i], hs, 8, nh);
    if (nc < 2 || nc != nh) return false;
    for (int k = 0; k < nc; k++) {
        g_gc_place[k] = tb_find_place(hs[k], cams[k]);
        if (!g_gc_place[k]) return false;
    }
    g_gc_n = nc;
    std::printf("[groupcam] %d fighters:", nc);
    for (int k = 0; k < nc; k++) std::printf(" %08X", g_gc_place[k]);
    std::printf("\n"); std::fflush(stdout);
    return true;
}

/* Once per pad poll: aim the camera. The writing happens when the game would steer each camera (training_icall). */
void groupcam_tick()
{
    if (!kExp) return;   /* experiment */
    const unsigned long long now = GetTickCount64();
    if (!g_set_groupcam || !training_fight_scene()) {
        if (!training_fight_scene() && now - g_gc_seen > 3000) { g_gc_ready = false; g_gc_have = false; g_gc_fight_t0 = 0; g_gc_n = 0; }
        if (!g_set_groupcam) { g_gc_ready = false; g_gc_have = false; }
        return;
    }
    g_gc_seen = now;
    if (!g_gc_fight_t0) g_gc_fight_t0 = now;
    if (!g_gc_ready) {
        if (now - g_gc_fight_t0 < 1500 || !gc_find_places()) return;   /* the game's camera through the start of the fight */
        g_gc_ready = true;
    }
    if (pause_up()) { g_gc_t = now; return; }
    float p[8][3], c[3] = { 0, 0, 0 };
    for (int k = 0; k < g_gc_n; k++) {
        for (int i = 0; i < 3; i++) p[k][i] = cam_get(g_gc_place[k] + i * 4);
        if (!(std::fabs(p[k][0]) < 2000.0f && std::fabs(p[k][1]) < 200.0f && std::fabs(p[k][2]) < 2000.0f)) { g_gc_ready = false; g_gc_have = false; return; }
        for (int i = 0; i < 3; i++) c[i] += p[k][i] / g_gc_n;
    }
    float spread = 0.0f;   /* furthest fighter from the middle, flat */
    for (int k = 0; k < g_gc_n; k++) {
        const float dx = p[k][0] - c[0], dz = p[k][2] - c[2];
        const float d = std::sqrt(dx * dx + dz * dz);
        if (d > spread) spread = d;
    }
    /* behind Player 1 (fighter 0) as seen from the opponent (the last one), turned 40 degrees to one side */
    float ax = p[g_gc_n - 1][0] - p[0][0], az = p[g_gc_n - 1][2] - p[0][2];
    float al = std::sqrt(ax * ax + az * az);
    if (al < 0.01f) { ax = 0; az = 1; al = 1; }
    ax /= al; az /= al;
    float nx = -az, nz = ax;
    if (g_gc_have) {   /* stay on the side the camera is on */
        const float vx = g_gc_pos[0] - c[0], vz = g_gc_pos[2] - c[2];
        if (nx * vx + nz * vz < 0) { nx = -nx; nz = -nz; }
    }
    float ox = -ax * 0.77f + nx * 0.64f, oz = -az * 0.77f + nz * 0.64f;
    const float ol = std::sqrt(ox * ox + oz * oz); ox /= ol; oz /= ol;
    /* the nearest distance, from 4.5 + 1.1 x spread, at which every fighter (feet to head) is inside 75% of the
     * picture (50 degrees high, 16:9); a fighter between the camera and the middle otherwise drops out at the bottom */
    const float want_look[3] = { c[0], c[1] + 1.0f, c[2] };
    float dist = 4.5f + spread * 1.1f;
    for (int step = 0; step < 24 && dist < 16.0f; step++, dist += 0.5f) {
        const float cp[3] = { c[0] + ox * dist, c[1] + 3.0f + dist * 0.5f, c[2] + oz * dist };
        float f[3] = { want_look[0] - cp[0], want_look[1] - cp[1], want_look[2] - cp[2] };
        const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
        for (int i = 0; i < 3; i++) f[i] /= fl;
        const float yaw = std::atan2(f[0], f[2]);
        const float r[3] = { std::cos(yaw), 0.0f, -std::sin(yaw) };
        const float u[3] = { f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0] };
        bool fits = true;
        for (int k = 0; k < g_gc_n && fits; k++)
            for (int part = 0; part < 2 && fits; part++) {   /* feet and head */
                const float v[3] = { p[k][0] - cp[0], p[k][1] + part * 2.0f - cp[1], p[k][2] - cp[2] };
                const float z = v[0] * f[0] + v[1] * f[1] + v[2] * f[2];
                const float x = v[0] * r[0] + v[1] * r[1] + v[2] * r[2], y = v[0] * u[0] + v[1] * u[1] + v[2] * u[2];
                if (z < 1.0f || std::fabs(x) > z * 0.829f * 0.75f || std::fabs(y) > z * 0.466f * 0.75f) fits = false;
            }
        if (fits) break;
    }
    const float want_pos[3] = { c[0] + ox * dist, c[1] + 3.0f + dist * 0.5f, c[2] + oz * dist };
    if (!g_gc_have) {
        for (int i = 0; i < 3; i++) { g_gc_pos[i] = want_pos[i]; g_gc_look[i] = want_look[i]; }
        g_gc_have = true; g_gc_t = now;
        std::printf("[groupcam] on: middle %.1f %.1f %.1f, spread %.1f, distance %.1f\n", c[0], c[1], c[2], spread, dist);
        std::fflush(stdout);
    }
    const float dt = (float)(now - g_gc_t) / 1000.0f; g_gc_t = now;
    const float kp = 1.0f - std::exp(-dt / 0.35f), kl = 1.0f - std::exp(-dt / 0.15f);   /* glide: settles in about a second */
    for (int i = 0; i < 3; i++) { g_gc_pos[i] += (want_pos[i] - g_gc_pos[i]) * kp; g_gc_look[i] += (want_look[i] - g_gc_look[i]) * kl; }
    for (int k = 0; k < g_gc_n && k < 8; k++) for (int i = 0; i < 3; i++) g_gc_fp[k][i] = p[k][i];
    g_gc_np = g_gc_n;
    { static unsigned long long lastlog = 0; static const bool dbg = exp_env("GROUPCAM_DBG") != nullptr;   /* GROUPCAM_DBG=1 (test only) */
      if (dbg && now - lastlog > 1000) { lastlog = now;
        std::printf("[groupcam] spread %.1f dist %.1f cam %.1f %.1f %.1f", spread, dist, g_gc_pos[0], g_gc_pos[1], g_gc_pos[2]);
        for (int q = 0; q < g_gc_n; q++) std::printf(" | f%d %.1f %.1f %.1f", q, p[q][0], p[q][1], p[q][2]);
        std::printf("\n"); std::fflush(stdout); } }
}

/* Writes the camera object like Free Camera does, looking from g_gc_pos at g_gc_look. */
void groupcam_write(uint32_t o)
{
    if (!kExp) return;   /* experiment */
    float f[3] = { g_gc_look[0] - g_gc_pos[0], g_gc_look[1] - g_gc_pos[1], g_gc_look[2] - g_gc_pos[2] };
    const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (fl < 0.001f) return;
    for (int i = 0; i < 3; i++) f[i] /= fl;
    const float yaw = std::atan2(f[0], f[2]), sy = std::sin(yaw), cy = std::cos(yaw);
    const float r[3] = { cy, 0.0f, -sy };
    const float u[3] = { f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0] };
    const float* p = g_gc_pos;
    const float world[16] = { r[0], r[1], r[2], 0, u[0], u[1], u[2], 0, f[0], f[1], f[2], 0, p[0], p[1], p[2], 1 };
    const float view[16] = { r[0], u[0], f[0], 0, r[1], u[1], f[1], 0, r[2], u[2], f[2], 0,
                             -(p[0] * r[0] + p[1] * r[1] + p[2] * r[2]), -(p[0] * u[0] + p[1] * u[1] + p[2] * u[2]),
                             -(p[0] * f[0] + p[1] * f[1] + p[2] * f[2]), 1 };
    for (int i = 0; i < 16; i++) { cam_put(o + 0x10 + i * 4, view[i]); cam_put(o + 0x50 + i * 4, world[i]); }
    for (int i = 0; i < 4; i++) cam_put(o + 0x90 + i * 4, i < 3 ? p[i] : 1.0f);
}

/* The two fighters' places + 0x70, P1 first: its objects are made first, so at the lower address. */
bool tb_fighters(uint32_t* obj)
{
    obj[0] = obj[1] = 0;
    const int n = tb_has_partner() ? 3 : 2;
    uint32_t low[3] = { 0, 0, 0 };
    int have = 0;
    for (int i = 0; i < g_bal_nobj; i++) have = tb_lowest(g_bal_obj[i], low, n, have);
    if (have < n) return false;
    const uint32_t h[3] = { low[0], low[n - 1], n == 3 ? low[1] : 0 };
    for (int k = 0; k < n; k++) {
        if (!g_tb_place[k]) {
            const uint32_t cam = tb_camera(k);
            if (!cam) return false;
            g_tb_place[k] = tb_find_place(h[k], cam);
            if (!g_tb_place[k]) return false;
            std::printf("[tb] fighter %d health %08X place %08X, %d from it\n", k, h[k], g_tb_place[k], (int)(g_tb_place[k] - h[k]));
            std::fflush(stdout);
        }
        if (k < 2) obj[k] = g_tb_place[k] + 0x70;
    }
    return true;
}

float g_tb_spawn[2][2];
bool g_tb_spawned = false;

float tb_dist(uint32_t obj, float x, float z)
{
    const float dx = cam_get(obj - 0x70) - x, dz = cam_get(obj - 0x68) - z;
    return std::sqrt(dx * dx + dz * dz);
}

/* The left stick for fighter "who" that points at a place: sticks are read relative to its camera. */
void tb_stick_to(int who, uint32_t obj, float x, float z, float tilt)
{
    const uint32_t cam = tb_camera(who);
    if (!cam) return;
    float dx = x - cam_get(obj - 0x70), dz = z - cam_get(obj - 0x68);
    const float len = std::sqrt(dx * dx + dz * dz);
    if (len < 0.01f) return;
    dx /= len; dz /= len;
    const float sx = dx * cam_get(cam + 0x50) + dz * cam_get(cam + 0x58);
    const float sy = dx * cam_get(cam + 0x70) + dz * cam_get(cam + 0x78);
    g_tb_lx[who] = (uint16_t)(128.0f + sx * 127.0f * tilt);
    g_tb_ly[who] = (uint16_t)(128.0f - sy * 127.0f * tilt);
}

/* The opponent is brought to Player 1's ground, along the line between their spawn points, so they still
 * face each other. (The middle of that line on Namek is higher ground, and a fighter placed there ends up under it: tm2b.) */
void tb_place(const uint32_t* obj)
{
    if (!g_tb_spawned) {
        g_tb_spawned = true;
        const float ax = cam_get(obj[0] - 0x70), az = cam_get(obj[0] - 0x68), bx = cam_get(obj[1] - 0x70), bz = cam_get(obj[1] - 0x68);
        const float dx = bx - ax, dz = bz - az, len = std::sqrt(dx * dx + dz * dz);
        const float ux = len > 0.01f ? dx / len : 1.0f, uz = len > 0.01f ? dz / len : 0.0f;
        g_tb_spawn[0][0] = ax; g_tb_spawn[0][1] = az;
        g_tb_spawn[1][0] = ax + ux * k_tb_apart; g_tb_spawn[1][1] = az + uz * k_tb_apart;
        std::printf("[tb] spawns were %.1f %.1f and %.1f %.1f, height %.2f, opponent now %.1f %.1f\n", ax, az, bx, bz,
                    cam_get(obj[0] - 0x6C), g_tb_spawn[1][0], g_tb_spawn[1][1]);
        std::fflush(stdout);
    }
    const float y = cam_get(obj[0] - 0x6C);
    cam_put(obj[1] - 0x70, g_tb_spawn[1][0]); cam_put(obj[1] - 0x6C, y); cam_put(obj[1] - 0x68, g_tb_spawn[1][1]);
    cam_put(obj[1] - 0x60, g_tb_spawn[1][0]); cam_put(obj[1] - 0x5C, y); cam_put(obj[1] - 0x58, g_tb_spawn[1][1]);
}

/* The partner stands behind P1's left, as far back as k_tb_support_back, for the whole fight. */
/* Training (the maintainer 11-03): at the start of the fight the opponent is moved to k_train_apart in front of Player 1, on
 * the line between their spawns, and held there (x and z; height is free, so it can still fall and lie down), so
 * every skill reaches it without walking and it can't be knocked away. Off since 11-05 (the maintainer: the normal Training Mode,
 * normal spawns and knockdowns); TRAINING_HOLD=1 turns it on again. */
const float k_train_apart = 2.5f;
void pin_dummy()
{
    if (!kExp) return;   /* experiment */
    static const bool off = !(exp_env("TRAINING_HOLD") && exp_env("TRAINING_HOLD")[0] == '1');   /* off unless TRAINING_HOLD=1 (the maintainer 11-05) */
    static float px = 0, pz = 0; static uint32_t pinned = 0;
    if (off || !training_active() || g_tb_mode) return;
    if (!training_fight_scene()) { pinned = 0; return; }
    uint32_t obj[2];
    if (!pinned) {   /* once per fight: looking the places up again each frame drifted with Player 1 (nk1) */
        if (!tb_fighters(obj)) return;
        pinned = obj[1];
        const float ax = cam_get(obj[0] - 0x70), az = cam_get(obj[0] - 0x68), bx = cam_get(obj[1] - 0x70), bz = cam_get(obj[1] - 0x68);
        const float dx = bx - ax, dz = bz - az, len = std::sqrt(dx * dx + dz * dz);
        px = len > 0.01f ? ax + dx / len * k_train_apart : bx; pz = len > 0.01f ? az + dz / len * k_train_apart : bz;
        std::printf("[training] opponent held at %.1f %.1f, %.1f in front of player 1 (was %.1f away)\n", px, pz, k_train_apart, len); std::fflush(stdout);
    }
    cam_put(pinned - 0x70, px); cam_put(pinned - 0x68, pz);
    cam_put(pinned - 0x60, px); cam_put(pinned - 0x58, pz);
}

void tb_place_partner()
{
    if (!g_tb_place[2] || !g_tb_spawned) return;
    const float ax = g_tb_spawn[0][0], az = g_tb_spawn[0][1];
    float ux = g_tb_spawn[1][0] - ax, uz = g_tb_spawn[1][1] - az;
    const float len = std::sqrt(ux * ux + uz * uz);
    if (len < 0.01f) return;
    ux /= len; uz /= len;
    const float x = ax - ux * k_tb_support_back - uz * k_tb_support_left, z = az - uz * k_tb_support_back + ux * k_tb_support_left;
    const float y = cam_get(g_tb_place[0] + 4);
    const uint32_t p = g_tb_place[2];
    cam_put(p, x); cam_put(p + 4, y); cam_put(p + 8, z);
    cam_put(p + 0x10, x); cam_put(p + 0x14, y); cam_put(p + 0x18, z);
}

void tb_next_turn()
{
    g_tb_turn ^= 1;
    g_tb_guard[g_tb_turn] = false;   /* a guard lasts until that fighter's next turn */
    g_tb_state = TB_MENU; g_tb_row = 0; g_tb_ticks = 0;
    g_tb_gen = g_tb_gen + 1;
    std::printf("[tb] turn: fighter %d\n", g_tb_turn); std::fflush(stdout);
}

void tb_tick(uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (!kExp) return;   /* experiment */
    static uint16_t prev = 0xFFFF; static int prev_stick = 0;
    static unsigned long long last_fight = 0;
    const uint16_t UP = 0x0010, DOWN = 0x0040, CROSS = 0x4000, START = 0x0008;
    const uint16_t buttons = *b, pressed = (uint16_t)(buttons & ~prev);
    prev = buttons;
    const unsigned long long now = GetTickCount64();
    const bool paused = pause_up();
    g_set_turnbased = g_tb_mode;
    if (training_fight_scene() || paused) last_fight = now;
    /* The HUD isn't drawn under the pause menu, so only a longer gap, a reload, ends the fight */
    if (!g_tb_mode || now - last_fight > 3000) {
        g_tb_running = false; g_tb_ready = false; g_tb_spawned = false; g_tb_show = false;
        g_tb_place[0] = g_tb_place[1] = g_tb_place[2] = 0;
        g_tb_cam[0] = g_tb_cam[1] = g_tb_cam[2] = 0;
        g_tb_bar0 = 0;
        g_tb_buttons[0] = g_tb_buttons[1] = 0;
        return;
    }
    g_cellpad_want_p2 = 1;
    if (paused) { g_tb_show = false; return; }
    uint32_t obj[2];
    if (!training_fight_scene() || !tb_fighters(obj)) return;
    tb_place_partner();
    /* Restart puts the fighters back on their spawn points without a reload: start over. Only once the turns
     * have begun: rival intros (Luffy and Ace) move fighters around before that (cc1). */
    if (g_tb_running && g_tb_spawned && (tb_dist(obj[0], g_tb_spawn[0][0], g_tb_spawn[0][1]) > 20.0f ||
                                       tb_dist(obj[1], g_tb_spawn[1][0], g_tb_spawn[1][1]) > 20.0f)) {
        g_tb_ready = false; g_tb_running = false; g_tb_spawned = false; g_tb_show = false;
        g_tb_buttons[0] = g_tb_buttons[1] = 0;
        std::printf("[tb] fight restarted\n"); std::fflush(stdout);
    }
    /* Through the intros, which the pad can still skip, until the health bar comes in */
    if (!g_tb_ready || !g_tb_gauge || vm_read32(g_tb_gauge) != 0x00879EA0u || vm_read32(g_tb_gauge + 0x14) == 0) { tb_place(obj); return; }
    if (!g_tb_running) {
        tb_place(obj);
        g_tb_running = true; g_tb_turn = 1; g_tb_guard[0] = g_tb_guard[1] = false;
        tb_next_turn();
    }
    const int stick = *ly < 64 ? -1 : *ly > 192 ? 1 : 0;
    const bool go_up = (pressed & UP) || (stick == -1 && prev_stick != -1);
    const bool go_down = (pressed & DOWN) || (stick == 1 && prev_stick != 1);
    prev_stick = stick;
    uint16_t cmd[2] = { 0, 0 };
    g_tb_lx[0] = g_tb_lx[1] = 128; g_tb_ly[0] = g_tb_ly[1] = 128;
    g_tb_ticks++;
    const int me = g_tb_turn, foe = me ^ 1;
    const float foe_x = cam_get(obj[foe] - 0x70), foe_z = cam_get(obj[foe] - 0x68);
    switch (g_tb_state) {
    case TB_MENU:
        g_tb_show = true;
        if (go_up || go_down) { g_tb_row ^= 1; g_tb_gen = g_tb_gen + 1; }
        if (pressed & CROSS) {
            g_tb_show = false; g_tb_ticks = 0;
            if (g_tb_row == 0) { g_tb_state = TB_APPROACH; std::printf("[tb] fighter %d attacks from %.1f\n", me, tb_dist(obj[me], foe_x, foe_z)); }
            else { g_tb_guard[me] = true; g_tb_state = TB_GUARD; std::printf("[tb] fighter %d defends\n", me); }
            std::fflush(stdout);
        }
        break;
    case TB_APPROACH:
        if (tb_dist(obj[me], foe_x, foe_z) > k_tb_reach && g_tb_ticks < 400) { tb_stick_to(me, obj[me], foe_x, foe_z, k_tb_tilt); break; }
        std::printf("[tb] fighter %d reached %.1f after %d\n", me, tb_dist(obj[me], foe_x, foe_z), g_tb_ticks); std::fflush(stdout);
        g_tb_state = TB_TAP; g_tb_ticks = 0;
        break;
    case TB_TAP:
        if (g_tb_ticks >= 6 && g_tb_ticks < 9) cmd[me] = k_tb_square;
        if (g_tb_ticks >= 9) { g_tb_state = TB_WAIT; g_tb_ticks = 0; g_tb_last_act = now; }
        break;
    case TB_WAIT:   /* both fighters have stopped starting new states */
        if ((g_tb_ticks >= 20 && now - g_tb_last_act > 700) || g_tb_ticks > 300) { g_tb_state = TB_RETURN; g_tb_ticks = 0; }
        break;
    case TB_RETURN:
        if (tb_dist(obj[me], g_tb_spawn[me][0], g_tb_spawn[me][1]) > k_tb_home && g_tb_ticks <= 500) {
            tb_stick_to(me, obj[me], g_tb_spawn[me][0], g_tb_spawn[me][1], k_tb_tilt);
            break;
        }
        g_tb_state = TB_FACE; g_tb_ticks = 0;
        break;
    case TB_FACE:   /* a short tap turns them to face each other; the pin below keeps them on their spots */
        if (g_tb_ticks >= 8 && g_tb_ticks < 14)
            for (int k = 0; k < 2; k++)
                if (!g_tb_guard[k]) tb_stick_to(k, obj[k], cam_get(obj[k ^ 1] - 0x70), cam_get(obj[k ^ 1] - 0x68), k_tb_tilt);
        if (g_tb_ticks >= 34) tb_next_turn();
        break;
    case TB_GUARD:
        if (g_tb_ticks >= 30) tb_next_turn();
        break;
    }
    /* Hits don't push anyone: a fighter stays on its spot unless it is the one moving and attacking */
    static float pushed = 0.0f;
    const bool moving = g_tb_state == TB_APPROACH || g_tb_state == TB_TAP || g_tb_state == TB_WAIT || g_tb_state == TB_RETURN;
    for (int k = 0; k < 2; k++) {
        if (moving && k == g_tb_turn) continue;
        const float d = tb_dist(obj[k], g_tb_spawn[k][0], g_tb_spawn[k][1]);
        if (k != g_tb_turn && d > pushed) pushed = d;
        cam_put(obj[k] - 0x70, g_tb_spawn[k][0]); cam_put(obj[k] - 0x68, g_tb_spawn[k][1]);
        cam_put(obj[k] - 0x60, g_tb_spawn[k][0]); cam_put(obj[k] - 0x58, g_tb_spawn[k][1]);
    }
    if (g_tb_state == TB_MENU && pushed > 0.0f) { std::printf("[tb] largest push on the other fighter since the last menu: %.3f\n", pushed); std::fflush(stdout); pushed = 0.0f; }
    if (g_tb_guard[0]) cmd[0] |= k_tb_r1;
    if (g_tb_guard[1]) cmd[1] |= k_tb_r1;
    g_tb_buttons[0] = cmd[0]; g_tb_buttons[1] = cmd[1];
    *b = (uint16_t)((buttons & START) | cmd[0]); *lx = g_tb_lx[0]; *ly = g_tb_ly[0];
}

/* The menu, drawn with GDI at twice the size it is shown. Runs on the drawing thread. */
const uint32_t* tb_stamp(short* x, short* y, short* w, short* h, short* show_w, short* show_h)
{
    if (!kExp) return nullptr;   /* experiment */
    if (!g_tb_show || !training_active()) return nullptr;
    const int W = 480, H = 280;
    static uint32_t out[480 * 280];
    static unsigned drawn = 0;
    static const wchar_t* const rows[2] = { L"Attack", L"Defend" };
    if (drawn != g_tb_gen) {
        drawn = g_tb_gen;
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bm && bits) {
            HGDIOBJ old = SelectObject(dc, bm);
            uint32_t* p = (uint32_t*)bits;
            for (int j = 0; j < H; j++) for (int i = 0; i < W; i++) {
                const int v = 58 - j * 36 / H;
                uint32_t c = (uint32_t)((v << 16) | (v << 8) | v);
                if (i < 6 || j < 6 || i >= W - 6 || j >= H - 6) c = 0x00C89B28u;
                const int row_top = 104 + g_tb_row * 84;
                if (j >= row_top && j < row_top + 76 && i >= 14 && i < W - 14) {
                    const int edge = i - 14 < W - 15 - i ? i - 14 : W - 15 - i;
                    const int t = edge > 120 ? 255 : edge * 255 / 120;
                    const int rr = (v * (255 - t) + 232 * t) / 255, gg = (v * (255 - t) + 186 * t) / 255, bb = (v * (255 - t) + 40 * t) / 255;
                    c = (uint32_t)((rr << 16) | (gg << 8) | bb);
                }
                p[j * W + i] = c;
            }
            SetBkMode(dc, TRANSPARENT);
            HFONT big = CreateFontW(52, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            HFONT title = CreateFontW(44, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            HGDIOBJ oldf = SelectObject(dc, title);
            wchar_t head[32];
            swprintf(head, 32, L"Player %d's turn", g_tb_turn + 1);
            SetTextColor(dc, RGB(240, 180, 50));
            RECT rc = { 0, 18, W, 90 };
            DrawTextW(dc, head, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, big);
            for (int r = 0; r < 2; r++) {
                RECT rr = { 0, 104 + r * 84, W, 180 + r * 84 };
                SetTextColor(dc, r == g_tb_row ? RGB(255, 255, 255) : RGB(210, 210, 210));
                DrawTextW(dc, rows[r], -1, &rr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
            SelectObject(dc, oldf); DeleteObject(big); DeleteObject(title);
            GdiFlush();
            for (int i = 0; i < W * H; i++) {
                const uint32_t c = p[i];
                out[i] = 0xFF000000u | ((c & 0xFF) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFF);
            }
            SelectObject(dc, old);
            DeleteObject(bm);
        }
        DeleteDC(dc);
    }
    *x = 1016; *y = 200; *w = (short)W; *h = (short)H; *show_w = 240; *show_h = 140;
    return out;
}

void settings_tick()
{
    if (!g_set_stamina || !training_fight_scene()) return;   /* only fighters of the fight on screen (see bal_tick) */
    for (int i = 0; i < g_bal_nobj; i++) vm_write32(g_bal_obj[i] + 0x9Cu, vm_read32(g_bal_obj[i] + 0xA0u));
}

/* State of the AUTO_FIGHT auto-pilot, which is further down. */
struct AutoFight { bool on; int stage; int step; unsigned long long t0, t, press_until; uint16_t button; bool p1_moved; };
AutoFight g_auto = { false, -1, 0, 0, 0, 0, 0, false };

void pf_note_hud(uint32_t o);
extern uint32_t g_vg_arc;

volatile bool g_six_loading = false;   /* SIX_ICALL: from leaving the character select to the fight */

/* SIX_WATCH=<hex guest address> (test only): a hardware data breakpoint (debug register 0, 4 bytes, read or
 * write) on that guest word in every thread of the game, set from a helper thread once the match is being picked.
 * Each distinct host instruction address that touches it is kept with a count and printed as an offset into
 * JStarsRecomp.exe ("[sixwatch] +0x..."), to be named with llvm-symbolizer and the build-pdb symbols: that names
 * the recompiled game function (func_XXXXXXXX) that reads the slot. */
uint32_t g_six_role_ea[2] = { 0, 0 };
struct SixHit { uint64_t rip; unsigned n; uint64_t callers[8]; int ncallers; };
SixHit g_six_hits[64]; volatile int g_six_nhits = 0;
LONG CALLBACK six_veh(EXCEPTION_POINTERS* e)
{
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    /* SIX_3V3=2: debug registers 1 and 2 sit on the two Support units' role words; right after the game writes
     * one, a Support (3) becomes a partner (2), before anything reads it */
    if (e->ContextRecord->Dr6 & 6) {
        extern uint32_t g_six_role_ea[2];
        for (int k = 0; k < 2; k++)
            if ((e->ContextRecord->Dr6 & (2ull << k)) && g_six_role_ea[k] && vm_read32(g_six_role_ea[k]) == 3u) vm_write32(g_six_role_ea[k], 2u);
        e->ContextRecord->Dr6 = 0;
        return EXCEPTION_CONTINUE_EXECUTION;
    }
    if (!(e->ContextRecord->Dr6 & 1)) return EXCEPTION_CONTINUE_SEARCH;
    const uint64_t rip = e->ContextRecord->Rip;
    int i = 0;
    while (i < g_six_nhits && g_six_hits[i].rip != rip) i++;
    if (i == g_six_nhits && g_six_nhits < 64) {
        g_six_hits[i].rip = rip; g_six_hits[i].n = 0; g_six_hits[i].ncallers = 0;
        /* who called it: host frames unwound from the faulting context (named the same way, func_XXXXXXXX) */
        CONTEXT c = *e->ContextRecord;
        for (int f = 0; f < 8; f++) {
            DWORD64 img = 0;
            PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &img, nullptr);
            if (!fn) break;
            void* hd = nullptr; DWORD64 est = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, img, c.Rip, fn, &c, &hd, &est, nullptr);
            if (!c.Rip) break;
            g_six_hits[i].callers[g_six_hits[i].ncallers++] = c.Rip;
        }
        g_six_nhits = i + 1;
    }
    if (i < 64) g_six_hits[i].n++;
    e->ContextRecord->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}
DWORD WINAPI six_arm(LPVOID p)
{
    const uint64_t host = (uint64_t)(vm_base + (uint32_t)(uintptr_t)p);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 te; te.dwSize = sizeof te;
    int armed = 0;
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == GetCurrentThreadId()) continue;
        HANDLE th = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
        if (!th) continue;
        if (SuspendThread(th) != (DWORD)-1) {
            CONTEXT c = {}; c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
            if (GetThreadContext(th, &c)) {
                if (host != (uint64_t)vm_base) {
                    c.Dr0 = host;
                    c.Dr7 = (c.Dr7 & ~0xF0003ull) | 1ull | (3ull << 16) | (3ull << 18);   /* L0, read/write, 4 bytes */
                }
                if (g_six_role_ea[0]) {   /* L1, L2: write only (01), 4 bytes */
                    c.Dr1 = (uint64_t)(vm_base + g_six_role_ea[0]); c.Dr2 = (uint64_t)(vm_base + g_six_role_ea[1]);
                    c.Dr7 = (c.Dr7 & ~(0xFFull << 20) & ~0x3Cull) | (1ull << 2) | (1ull << 4) | (1ull << 20) | (3ull << 22) | (1ull << 24) | (3ull << 26);
                }
                if (SetThreadContext(th, &c)) armed++;
            }
            ResumeThread(th);
        }
        CloseHandle(th);
    }
    CloseHandle(snap);
    std::printf("[sixwatch] guest %08X (host %llX) armed in %d threads, exe base %p\n", (uint32_t)(uintptr_t)p,
                (unsigned long long)host, armed, (void*)GetModuleHandleA(nullptr));
    std::fflush(stdout);
    return 0;
}
/* SIX_STACKS=<seconds> (test only): that long after the character select is left, from a helper thread, every
 * other thread of the game is paused and its host call stack (12 frames) printed as exe offsets, to name with
 * llvm-symbolizer on build-pdb: where a stuck "Now loading" waits. Once. */
DWORD WINAPI six_stacks(LPVOID)
{
    const uint64_t base = (uint64_t)GetModuleHandleA(nullptr);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 te; te.dwSize = sizeof te;
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == GetCurrentThreadId()) continue;
        HANDLE th = OpenThread(THREAD_GET_CONTEXT | THREAD_SUSPEND_RESUME | THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        if (!th) continue;
        if (SuspendThread(th) != (DWORD)-1) {
            CONTEXT c = {}; c.ContextFlags = CONTEXT_FULL;
            if (GetThreadContext(th, &c)) {
                std::printf("[sixstack] thread %lu:", te.th32ThreadID);
                for (int f = 0; f < 12 && c.Rip; f++) {
                    const uint64_t rip = c.Rip;
                    if (rip >= base && rip < base + 0x10000000ull) std::printf(" +0x%llX", (unsigned long long)(rip - base));
                    else std::printf(" (%llX)", (unsigned long long)rip);
                    DWORD64 img = 0;
                    PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &img, nullptr);
                    if (!fn) break;
                    void* hd = nullptr; DWORD64 est = 0;
                    RtlVirtualUnwind(UNW_FLAG_NHANDLER, img, c.Rip, fn, &c, &hd, &est, nullptr);
                }
                std::printf("\n");
            }
            ResumeThread(th);
        }
        CloseHandle(th);
    }
    CloseHandle(snap);
    std::fflush(stdout);
    return 0;
}
void six_stacks_tick(bool picking)
{
    if (!kExp) return;   /* experiment */
    static const char* e = exp_env("SIX_STACKS");
    static unsigned long long left = 0; static bool done = false, was = false;
    if (!e || done) return;
    const unsigned long long now = GetTickCount64();
    if (was && !picking && !left) left = now;
    was = picking;
    if (left && now - left >= (unsigned long long)std::atoi(e) * 1000ull) {
        done = true;
        HANDLE t = CreateThread(nullptr, 0, six_stacks, nullptr, 0, nullptr);
        if (t) { WaitForSingleObject(t, 10000); CloseHandle(t); }
    }
}
void six_watch_tick(bool picking)
{
    if (!kExp) return;   /* experiment */
    six_stacks_tick(picking);
    static const char* e0 = exp_env("SIX_WATCH");
    static const bool role = exp_env("SIX_3V3") && exp_env("SIX_3V3")[0] == '2';
    static const char* e = e0 ? e0 : (role ? "0" : nullptr);
    static bool armed = false; static int printed = 0;
    if (!e) return;
    if (role && !g_six_role_ea[0]) {
        const uint32_t w = vm_read32(vm_read32(0x008D3888u - 0x7A90u));
        if (w > 0x10000u && w < 0xF0000000u) {
            g_six_role_ea[0] = w + 0x60 + 4 * 0x94 + 8; g_six_role_ea[1] = w + 0x60 + 5 * 0x94 + 8;
            std::printf("[six] role watch on %08X %08X\n", g_six_role_ea[0], g_six_role_ea[1]); std::fflush(stdout);
        }
    }
    /* armed again every half second until 20 s after the character select is left: the match is loaded by threads
     * made after the first arming (sixwatch: no game hit after the select) */
    static unsigned long long last = 0, left = 0;
    const unsigned long long now = GetTickCount64();
    if (armed && !picking && !left) left = now;
    if (picking) left = 0;
    const bool again = armed && now - last > 500 && (picking || (left && now - left < 20000));
    if ((!armed && picking) || again) {
        if (!armed) AddVectoredExceptionHandler(1, six_veh);
        armed = true; last = now;
        HANDLE t = CreateThread(nullptr, 0, six_arm, (LPVOID)(uintptr_t)std::strtoul(e, nullptr, 16), 0, nullptr);
        if (t) { WaitForSingleObject(t, 5000); CloseHandle(t); }
    }
    const uint64_t base = (uint64_t)GetModuleHandleA(nullptr);
    while (printed < g_six_nhits) {
        const SixHit& h = g_six_hits[printed++];
        std::printf("[sixwatch] new hit +0x%llX at %llu callers", (unsigned long long)(h.rip - base), GetTickCount64());
        for (int f = 0; f < h.ncallers; f++) std::printf(" +0x%llX", (unsigned long long)(h.callers[f] - base));
        std::printf("\n");
        std::fflush(stdout);
    }
}
/* MODEL_DETAIL / OBJECT_DISTANCE ("Model detail" and "Object draw distance" in the launcher). Map objects placed by
 * locators each own a LOD object (vtable 0x008843D0, 0x70 bytes, pointer at instance+0x80C) whose virtual select method
 * func_003959C8 runs every frame with the object in r3: squared distance to the camera against +0x50 (LOD 0 up to,
 * default 30), +0x54 (LOD 1 up to, 60), and when +0x58 != 0 a cull distance +0x5C (100) beyond which nothing is
 * drawn; the chosen level goes to +0x60. Defaults from func_003955B4, per-object values from the stage's
 * LODModelInfo chunk (func_00366398 -> func_003629E4). Each object's own values are kept and scaled here, just before
 * the game reads them. docs/archive/jstars-notes/GRAPHICS_MAP.md. */
struct LodOrig { float d0, d1, cull; uint32_t w0, w1, wc, flag; };
std::mutex g_lod_mutex;
std::unordered_map<uint32_t, LodOrig> g_lod_orig;
std::atomic<int> g_lod_idle_generation{-1};
// Base initialization resets the tracked fields; it does not prove allocator
// ownership. Destruction retires them before free. Neither event reads guest
// storage, whose vtable may still describe the old object or uninitialized data.
void lod_baseline_reset(uint32_t o)
{
    if (o < 0x10000u || o >= 0xF0000000u) return;
    std::lock_guard<std::mutex> lock(g_lod_mutex);
    g_lod_orig.erase(o);
}
// Fields changed by the game are new originals; unchanged fields can still be
// this hook's scaled output. Reconcile each field before a generation sweep.
void lod_original_changes(LodOrig& lo, uint32_t r0, uint32_t r1, uint32_t rc, uint32_t flag, float prior_od)
{
    if (r0 != lo.w0) std::memcpy(&lo.d0, &r0, 4);
    if (r1 != lo.w1) std::memcpy(&lo.d1, &r1, 4);
    if (rc != lo.wc) std::memcpy(&lo.cull, &rc, 4);
    if (flag != (prior_od == 0.0f ? 0u : lo.flag)) lo.flag = flag;
}
void lod_select_hook(uint32_t o)
{
    const int generation = jsp_setting_gen();
    // Published only after a normal restoration and ledger discard under the
    // mutex. A later settings generation always takes the synchronized path.
    if (g_lod_idle_generation.load(std::memory_order_acquire) == generation) return;
    std::lock_guard<std::mutex> lock(g_lod_mutex);
    /* VEGETATION is an experiment. Keep its existing suppression bookkeeping
     * separate: a hidden object's zero cull distance is this hook's output. */
    static const float veg = [] { const char* e = exp_env("VEGETATION");
                                   float v = e ? (float)std::atof(e) : 1.0f;
                                   return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v; }();
    /* Live: the in-game Graphics page changes MODEL_DETAIL and OBJECT_DISTANCE. Objects already seen are rescaled from their own
     * stored originals and written back at once; the rest follow at their next call. */
    static float md = 1.0f, od = 1.0f;
    static int lgen = -1;
    bool refreshed = false;
    if (lgen != generation) {
        const float prior_od = od;
        const auto inputs = jpss::reader_snapshot();
        float v = session_setting_float(inputs.live[(size_t)jpss::Key::ModelDetail], 1.0f); md = v < 0.25f ? 0.25f : v > 100.0f ? 100.0f : v;
        v = session_setting_float(inputs.live[(size_t)jpss::Key::ObjectDistance], 1.0f); od = v < 0.0f ? 1.0f : v > 100.0f ? 100.0f : v;
        // Retaining the pre-snapshot generation causes another refresh on the
        // next hook when an update overlaps this one.
        lgen = generation;
        refreshed = true;
        for (auto& kv : g_lod_orig) {
            LodOrig& lo = kv.second;
            if (kv.first < 0x10000u || kv.first >= 0xF0000000u || vm_read32(kv.first) != 0x008843D0u) continue;
            if (veg >= 1.0f)
                lod_original_changes(lo, vm_read32(kv.first + 0x50), vm_read32(kv.first + 0x54),
                                     vm_read32(kv.first + 0x5C), vm_read32(kv.first + 0x58), prior_od);
            const float n0 = lo.d0 * md, n1 = lo.d1 * md, nc = od > 0.0f ? lo.cull * od : lo.cull;
            std::memcpy(&lo.w0, &n0, 4); std::memcpy(&lo.w1, &n1, 4); std::memcpy(&lo.wc, &nc, 4);
            vm_write32(kv.first + 0x50, lo.w0); vm_write32(kv.first + 0x54, lo.w1); vm_write32(kv.first + 0x5C, lo.wc);
            vm_write32(kv.first + 0x58, od == 0.0f ? 0 : lo.flag);   /* never stop drawing / the object's own cull switch */
        }
    }
    if (md == 1.0f && od == 1.0f && veg >= 1.0f) {
        // Overrides are restored. Retaining their ledger would let a later
        // local preference edit overwrite a new stage's objects at reused EAs.
        if (refreshed) g_lod_orig.clear();
        if (g_lod_orig.empty()) g_lod_idle_generation.store(generation, std::memory_order_release);
        return;
    }
    g_lod_idle_generation.store(-1, std::memory_order_release);
    if (o < 0x10000u || o >= 0xF0000000u || vm_read32(o) != 0x008843D0u) return;
    const uint32_t r0 = vm_read32(o + 0x50), r1 = vm_read32(o + 0x54), rc = vm_read32(o + 0x5C), flag = vm_read32(o + 0x58);
    auto it = g_lod_orig.find(o);
    if (it == g_lod_orig.end() || r0 != it->second.w0 || r1 != it->second.w1 || rc != it->second.wc
        || (veg >= 1.0f && flag != (od == 0.0f ? 0u : it->second.flag))) {
        LodOrig lo; std::memcpy(&lo.d0, &r0, 4); std::memcpy(&lo.d1, &r1, 4); std::memcpy(&lo.cull, &rc, 4);
        lo.flag = flag;
        if (it != g_lod_orig.end()) {
            if (veg >= 1.0f) {
                lo = it->second;
                lod_original_changes(lo, r0, r1, rc, flag, od);
            } else {
                lo.flag = it->second.flag;
                if (r0 == it->second.w0) lo = it->second; // retain legacy vegetation suppression bookkeeping
            }
        }
        const float n0 = lo.d0 * md, n1 = lo.d1 * md, nc = od > 0.0f ? lo.cull * od : lo.cull;
        std::memcpy(&lo.w0, &n0, 4); std::memcpy(&lo.w1, &n1, 4); std::memcpy(&lo.wc, &nc, 4);
        g_lod_orig[o] = lo;
        static int nlog = 0;
        if (nlog++ < 6) std::printf("[lod] %08X: detail %g/%g -> %g/%g, cull %s %g -> %g\n", o, lo.d0, lo.d1, n0, n1,
                                    vm_read32(o + 0x58) ? "on" : "off", lo.cull, nc);
        it = g_lod_orig.find(o);
    }
    vm_write32(o + 0x50, it->second.w0);
    vm_write32(o + 0x54, it->second.w1);
    vm_write32(o + 0x5C, it->second.wc);
    if (od == 0.0f) vm_write32(o + 0x58, 0);   /* never stop drawing */
    if (veg < 1.0f && it->second.flag) {
        const uint32_t h = (o >> 4) * 2654435761u;
        if ((float)(h >> 8) / 16777216.0f >= veg) { vm_write32(o + 0x58, 1); vm_write32(o + 0x5C, 0); }   /* hidden */
    }
}

/* Impossible AI and KOs to win: what they need from the indirect calls (called first in training_icall). */
void impossible_icall(uint32_t target, uint64_t* gpr)
{
    const uint32_t o = (uint32_t)gpr[3];
    const bool heap = o >= 0x10000000u && o < 0x20000000u && !(o & 3);
    /* Impossible bit 1: the AI unit (func_0001F758's r3: +0x14 bit 1 = a CPU, +0x18 battle unit index, +0x1C team,
     * +0x20 AI level) of an Impossible CPU gets level 19 */
    if (target == 0x0001F758u && heap && (vm_read32(o + 0x14) & 2u) &&
        (imp_bits_for(vm_read32(o + 0x18), vm_read32(o + 0x1C)) & 1) && vm_read32(o + 0x20) != 19u) {
        static int said = 0;
        if (said++ < 8) { std::printf("[imp] AI unit %08X (unit %u, team %u): level %u -> 19\n", o, vm_read32(o + 0x18), vm_read32(o + 0x1C), vm_read32(o + 0x20)); std::fflush(stdout); }
        vm_write32(o + 0x20, 19u);
    }
    /* IMP_LOG=1 (test only): every 10 s each fighter's health and the damage it took (health objects in slot order) */
    { static const bool imp_log = std::getenv("IMP_LOG") != nullptr;
      if (imp_log && (target == 0x00085CECu || target == 0x00085B84u)) {
          static uint32_t ho[8]; static long long dmg[8]; static int kos[8]; static int nh = 0; static unsigned long long t0 = 0, last = 0;
          const int32_t max = heap ? (int32_t)vm_read32(o + 0x98) : 0;
          if (max > 0 && max <= 1000000) {
              int i = 0; while (i < nh && ho[i] != o) i++;
              if (i == nh && nh < 8) { ho[nh] = o; dmg[nh] = 0; kos[nh] = 0; nh++; }
              if (i < 8 && target == 0x00085B84u) {
                  const int32_t d = (int32_t)gpr[4], cur = (int32_t)vm_read32(o + 0x90);
                  if (d > 0 && d <= 1000000) { dmg[i] += d < cur ? d : (cur > 0 ? cur : 0); if (cur > 0 && d >= cur) kos[i]++; }
              }
              const unsigned long long now = GetTickCount64();
              if (!t0) t0 = last = now;
              if (now - last >= 10000) { last = now;
                  int order[8]; for (int k = 0; k < nh; k++) order[k] = k;
                  for (int a = 0; a < nh; a++) for (int c = a + 1; c < nh; c++) if (ho[order[c]] < ho[order[a]]) { const int t = order[a]; order[a] = order[c]; order[c] = t; }
                  std::printf("[imp] t=%llus", (now - t0) / 1000);
                  for (int k = 0; k < nh; k++) { const int j = order[k];
                      std::printf(" | f%d hp %d/%d took %lld ko %d", k, (int32_t)vm_read32(ho[j] + 0x90) / 100, (int32_t)vm_read32(ho[j] + 0x98) / 100, dmg[j] / 100, kos[j]); }
                  std::printf("\n"); std::fflush(stdout);
              }
          }
      } }
    /* KOs to win. The two KO counter objects (vtable 0x00876558: +0x24 the KOs that side has scored, +0x28 how many it
     * needs) are found in the heap while a fight is on (the HUD reads health through 0x00085CEC every frame); red's is
     * the lower address. The Impossible fight is fixed: red needs 1 KO, blue 2 (the AI must knock the players out twice).
     * KO_LOG=1 (test only): the counters and every KO. */
    static const bool ko_log = std::getenv("KO_LOG") != nullptr;
    /* FIX (rollback determinism): in a rollback match (g_ko_track) the search below is READ-ONLY and the custom limit is off. The limit was written
     * into the guest's +0x28 once, from a scan timed by the wall clock (a different tick on each PC), and a rollback to before that write restored the
     * old limit with nothing to write it again: the two PCs could play to different KO counts. The option itself is a local Stage Select choice (L1 /
     * R1, Free Battle only), not something the two PCs share, so in a match the game's own limit applies on both; one line per fight says so. */
    const bool ko_rb = g_ko_track != 0;
    const bool ko_imp = !ko_rb && g_imp_mode != 0 && g_ko_fb;
    const int ko_limit = ko_rb || ko_imp ? 0 : (g_ko_fb && g_ko_win != 3 ? g_ko_win : 0);
    if (heap && !ko_rb && (target == 0x00139E04u || target == 0x00139F84u) && vm_read32(o) == 0x0087A2E0u && g_ko_limit_now >= 4 && vm_read32(o + 0x14) == 3u) {
        /* both the bar's update (func_00139E04) and its draw (func_00139F84) run its logic, and the game writes the real
         * count and limit into it between them: with only one of them given the 3-segment view, the bar went back and
         * forth between "one KO left" and not, and played that sound every frame (4 or 5 KOs to win) */
        /* only while the bar is in its normal state (+0x14 == 3): once the match is won (state 4, then 5) the game writes
         * the real count and limit into +0x3C / +0x40 every frame, and overwriting them made the count flip each frame,
         * which replayed the KO sound over and over (4 or 5 KOs to win). */
        /* 4 or 5 KOs: the KO bar (one per side, +0x38 the side) only has 1-3 KO layouts, so it shows the 3-KO layout
         * (+0x48 0, +0x40 3) filling on the last 3 KOs, full when the match ends (a two-bar look is still to come) */
        const uint32_t side = vm_read32(o + 0x38) & 1u, ctr = g_ko_counter[side];
        const int count = (ctr >= 0x10000000u && ctr < 0x20000000u && vm_read32(ctr) == 0x00876558u) ? (int32_t)vm_read32(ctr + 0x24) : 0;
        const int shown = count - (g_ko_limit_now - 3);
        vm_write32(o + 0x48, 0); vm_write32(o + 0x40, 3); vm_write32(o + 0x3C, (uint32_t)(shown < 0 ? 0 : shown > 3 ? 3 : shown));
    }
    if ((ko_limit > 0 || ko_imp || ko_log || g_ko_track) && target == 0x00085CECu) {
        static unsigned long long last_hud = 0;
        unsigned long long& last_scan = g_ko_last_scan; int& found = g_ko_found;   /* FIX: file scope, jsp_ko_counters_reset clears them */
        static int32_t last_cnt[2] = { -1, -1 };
        const unsigned long long now = GetTickCount64();
        if (now - last_hud > 5000) { found = 0; last_cnt[0] = last_cnt[1] = -1;   /* a new fight */
            if (ko_rb && g_ko_fb && (g_ko_win != 3 || g_imp_mode != 0)) { std::printf("[ko] rollback match: the custom KOs to win is off (the game's own limit on both PCs)\n"); std::fflush(stdout); } }
        last_hud = now;
        g_ko_limit_now = ko_limit;
        if ((ko_log || ko_imp) && found >= 2) for (int s = 0; s < 2; s++) {
            const uint32_t a = g_ko_counter[s];
            if (vm_read32(a) != 0x00876558u) continue;
            const int32_t cnt = (int32_t)vm_read32(a + 0x24);
            if (cnt != last_cnt[s]) { last_cnt[s] = cnt; std::printf("[ko] %s: %d of %d\n", s == 0 ? "red" : "blue", cnt, (int32_t)vm_read32(a + 0x28)); std::fflush(stdout); }
        }
        if (found < 2 && now - last_scan > 2000) {   /* fight objects sit at 0x19E00000 and up */
            last_scan = now; found = 0;
            for (uint32_t page = 0x19000000u; page < 0x20000000u; ) {
                MEMORY_BASIC_INFORMATION mi;
                if (!VirtualQuery(vm_base + page, &mi, sizeof mi)) break;
                const uint64_t end64 = (uint64_t)((uint8_t*)mi.BaseAddress - vm_base) + mi.RegionSize;
                const uint32_t region_end = end64 > 0x20000000ull ? 0x20000000u : (uint32_t)end64;
                const bool readable = mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
                const uint32_t from = page;
                page = region_end > page ? region_end : page + 0x1000u;
                if (!readable) continue;
                for (uint32_t a = (from + 3u) & ~3u; a + 0x30u < region_end; a += 4) {
                    if (vm_read32(a) != 0x00876558u) continue;
                    const int32_t cnt = (int32_t)vm_read32(a + 0x24), lim = (int32_t)vm_read32(a + 0x28);
                    if (cnt < 0 || cnt > 20 || lim < 1 || lim > 20 || cnt > lim) continue;   /* FIX: +0x24 (scored) at most +0x28 (limit) */
                    const int want = ko_imp ? (found == 0 ? 1 : 2) : ko_limit;
                    if (found < 2) g_ko_counter[found] = a;
                    found++;
                    if (ko_log) { std::printf("[ko] counter %08X count %d limit %d -> %d%s\n", a, cnt, lim, want > 0 ? want : lim, ko_imp ? " (Impossible fight: fixed)" : ""); std::fflush(stdout); }
                    if (!ko_rb && want > 0 && lim != want) vm_write32(a + 0x28, (uint32_t)want);   /* FIX: never a guest write in a rollback match (want is 0 there anyway) */
                }
            }
        }
    }
    /* the VS loading screen is up while its classes get calls (for the star tint there) */
    if (heap) { const uint32_t vt = vm_read32(o); if (vt == 0x00882220u || vt == 0x008822C8u || vt == 0x00882378u) g_vs_screen_ms = GetTickCount64(); }
}

int training_icall(uint32_t target, uint64_t* gpr)
{
    if (g_ghost_rec_on && jsp_ghost_rec_icall) jsp_ghost_rec_icall(target, gpr);   /* the ghost recorder's notes (read only); 0 = off, the default */
    if (jsp_gt_icall) jsp_gt_icall(target, gpr);   /* GT1: the fight's time rule object, for the ghost match's 300 s (feat_ghost_training.cpp; one compare) */
    if (six_icall) six_icall(target, gpr);   /* feat_3v3.cpp */
    if (train_opt_icall) train_opt_icall(target, gpr);   /* feat_training_opts.cpp */
    if (arc_coop_icall) arc_coop_icall(target, gpr);   /* feat_arcade_coop.cpp */
    if (model_preview_icall) model_preview_icall(target, gpr);   /* feat_model_preview.cpp */
    if (target == 0x003959C8u) {
        if (!JSP_LOD_ENTRY_HOOKS_VERIFIED || !jsp_lod_hooks_active()) lod_select_hook((uint32_t)gpr[3]);
        return 0; // the verified entry wrapper applies it exactly once
    }
    impossible_icall(target, gpr);
    if (g_probe_on == 1) probe_icall(target, (uint32_t)gpr[3], (uint32_t)gpr[4]);
    /* SIX_ICALL=1 (test only): calls into the setup-table functions (0x00183528..0x00186E00) while the match loads,
     * each target with its first arguments, the first 6 times each, to find what asks which slot is a Support. */
    { static const bool on = exp_env("SIX_ICALL") != nullptr;
      /* the call func_001855B4 makes with its stack copy of the 6 slots (r5; slot 0's character at +0x18): the
       * battle side's receiver */
      if (on) {
          const uint32_t c0 = vm_read32(0x009540F0u), c1 = vm_read32(0x009540F0u + 0x2C);
          for (int ri = 3; ri <= 6 && c0; ri++) {
              const uint32_t r = (uint32_t)gpr[ri];
              if (r < 0x00010000u || r >= 0xF0000000u || (r & 3)) continue;
              for (uint32_t o = 0; o <= 0x30; o += 4)
                  if (vm_read32(r + o) == c0 && vm_read32(r + o + 0x2C) == c1) {
                      static int n = 0;
                      if (n++ < 12) { std::printf("[sixcall] receiver %08X r%d=%08X (+0x%X) r3=%08X\n", target, ri, r, o, (uint32_t)gpr[3]); std::fflush(stdout); }
                      break;
                  }
          }
      }
      if (on && target >= 0x00183528u && target < 0x00186E00u) {
          static uint32_t seen[256]; static int cnt[256]; static int ns = 0;
          int i = 0; while (i < ns && seen[i] != target) i++;
          if (i == ns && ns < 256) { seen[ns] = target; cnt[ns] = 0; ns++; }
          if (i < 256 && cnt[i]++ < 6) {
              std::printf("[sixcall] %08X r3=%08X r4=%d r5=%d r6=%d\n", target, (uint32_t)gpr[3], (int)(int32_t)gpr[4],
                          (int)(int32_t)gpr[5], (int)(int32_t)gpr[6]);
              std::fflush(stdout);
          }
      } }
    if (g_tb_mode) {
        /* Battle HUD parts share a layout: slot 0x10 updates, slot 0x14 draws, +0x14 is 0 until they come in.
         * Skipping the draw hides the minimap, the timer, the top bar and the arc in the middle. */
        const uint32_t o = (uint32_t)gpr[3];
        if (o > 0x40000000u && o < 0x4CA30000u && (o & 3) == 0) {
            const uint32_t vt = vm_read32(o);
            if (vt >= 0x00879A48u && vt < 0x0087A400u) {
                if (vt == 0x00879EA0u) g_tb_gauge = o;   /* the health bar */
                if (vt == 0x00879DA0u) {
                    if (!g_tb_bar0 || o < g_tb_bar0) g_tb_bar0 = o;
                    if (o == g_tb_bar0 + 0x480u && target == vm_read32(vm_read32(vt + 0x14))) return 1;
                }
                const bool hide = vt == 0x00879FA0u || vt == 0x0087A160u || vt == 0x0087A2E0u || vt == 0x0087A1E0u || vt == 0x0087A260u;
                if (hide && target == vm_read32(vm_read32(vt + 0x14))) return 1;
            }
        }
    }
    { static const bool pf = exp_env("PROBE_FADE") != nullptr;
      const uint32_t o = (uint32_t)gpr[3];
      if (pf && o > 0x40000000u && o < 0x4CA30000u && (o & 3) == 0) { const uint32_t vt = vm_read32(o); if (vt >= 0x00879000u && vt < 0x0087B000u) pf_note_hud(o); } }
    if (training_active()) {
        const uint32_t o = (uint32_t)gpr[3];
        if (o > 0x40000000u && o < 0x4CA30000u && (o & 3) == 0 && vm_read32(o) == 0x0087A1E0u) g_vg_arc = o;
        if (o > 0x40000000u && o < 0x4CA30000u && (o & 3) == 0 && vm_read32(o) == 0x00879DA0u) {
            int i = 0;
            for (; i < g_ncombo_gauge; i++) if (g_combo_gauge[i] == o) break;
            if (i == g_ncombo_gauge && g_ncombo_gauge < 8) g_combo_gauge[g_ncombo_gauge++] = o;
        }
    }
    if (target == k_cam_update && vm_read32((uint32_t)gpr[3]) == k_cam_vt) {
        freecam_note((uint32_t)gpr[3]);
        if (training_active() && g_set_groupcam && g_gc_have && !g_set_freecam && !g_tb_running) { groupcam_write((uint32_t)gpr[3]); return 1; }
        if (training_active() && g_set_freecam && !g_tb_running) return 1;   /* the game stops steering the camera */
    }
    act_note(target, gpr);
    if (target == 0x0004296Cu) act_swap((uint32_t)gpr[3]);
    if (target == 0x0004296Cu && g_tb_running) g_tb_last_act = GetTickCount64();
    if (target == 0x0004296Cu && g_tb_mode && vm_read32((uint32_t)gpr[3] + 4) == 0) g_tb_ready = true;
    if ((target == 0x0049A490u || target == 0x00498EE0u) && vm_read32((uint32_t)gpr[3]) == k_pause_vt) {
        if (target == 0x0049A490u) pause_open(gpr);
        else { g_pause_obj = (uint32_t)gpr[3]; g_pause_ms = GetTickCount64(); }
    }
    if (training_active()) {
        if (target == 0x0004296Cu) bal_action((uint32_t)gpr[3]);
        else if (target == 0x00029E04u) {
            train_motion((uint32_t)gpr[3], (uint32_t)gpr[4]);
            bal_motion((uint32_t)gpr[3], (uint32_t)gpr[4], (uint32_t)gpr[5]);
        }
    }
    if (target == 0x0004296Cu && g_auto.on && vm_read32((uint32_t)gpr[3] + 4) == 0) g_auto.p1_moved = true;
    if (target == 0x0004296Cu && vm_read32((uint32_t)gpr[3] + 4) == 0) g_p1_can_move.store(true);   /* the Training readout waits for it */
    screens_note(target, (uint32_t)gpr[3]);
    static int dummy_mask = -1;
    if (dummy_mask < 0) { const char* e = std::getenv("TRAINING_DUMMY_TEST"); dummy_mask = e ? (int)std::strtol(e, nullptr, 16) : 0; }
    if (training_pad_getter(target) && vm_read32((uint32_t)gpr[3]) == 0x00875858u) {
        /* First time a fight reads a pad: a 0-star CPU's pad is handed to a
         * human driver (+0x18 and +0x1FC 3 -> 1). With the CPU driver its AI
         * still jumps and attacks when the player comes close (the maintainer 10-30,
         * tw1), even with the pad's getters answering "nothing pressed"; with
         * the human driver it never hit back in 12 hits (tw2). The getters
         * keep answering "nothing pressed" too, so a pad on port 2 can't move
         * it either. */
        const uint32_t o = (uint32_t)gpr[3];
        int i = 0;
        for (; i < g_npads; i++) if (g_pads[i] == o) break;
        if (i == g_npads && g_npads < 8) {
            g_pads[g_npads++] = o;
            const uint32_t slot = vm_read32(o + 0x14);
            const int mask = dummy_mask | g_dummy_live | (g_tb_mode ? 0xE : 0);   /* Turn-based: no AI, whatever the stars */
            if (training_practice_rules() && vm_read32(o + 0x18) == 3 && slot < 4 && ((mask >> slot) & 1) && g_ndummy < 4) {   /* GT0: never in a ghost match */
                g_dummy_pads[g_ndummy++] = o;
                vm_write32(o + 0x18, 1);
                vm_write32(o + 0x1FC, 1);
                std::printf("[training] pad 0x%08X (fighter %u) is the training dummy\n", o, slot);
            }
        }
        for (int k = 0; k < g_ndummy; k++)
            if (g_dummy_pads[k] == o && !(training_active() && g_set_turnbased) && !(train_opt_dummy_ai && train_opt_dummy_ai())) { gpr[3] = 0; return 1; }
    }
    /* SIX_PROBE: func_0008A540 makes a fighter's health object (class 0x00875198, 0x230 bytes) through a factory call;
     * the host frames above it name the battle code that creates the fighters (llvm-symbolizer on build-pdb). */
    if (target == 0x0008A540u) {
        static const bool sp = exp_env("SIX_PROBE") != nullptr; static int n = 0;
        if (sp && n < 12) { n++;
            void* fr[16]; const USHORT nf = RtlCaptureStackBackTrace(0, 16, fr, nullptr);
            const uint64_t base = (uint64_t)GetModuleHandleA(nullptr);
            std::printf("[six] health object made (#%d) at %llu, frames", n, GetTickCount64());
            for (USHORT f = 0; f < nf; f++) std::printf(" +0x%llX", (unsigned long long)((uint64_t)fr[f] - base));
            std::printf("\n"); std::fflush(stdout); }
    }
    if (target == 0x00085CECu) {
        g_hud_ms = GetTickCount64();
        g_hud_calls = g_hud_calls + 1;   // FIX (rollback start): counted, not timed: the net layer starts a match session at the first tick the game draws the fight HUD
        /* SIX_PROBE: a fighter's health object and its class (vtable), and the TOC entries that hold that vtable,
         * so its constructor -- run once per fighter while the match loads -- can be found by r2 offset. Once. */
        { static const bool sp = exp_env("SIX_PROBE") != nullptr; static bool done = false;
          if (sp && !done) { done = true;
              const uint32_t o = (uint32_t)gpr[3], vt = vm_read32(o);
              std::printf("[six] health object %08X, vtable %08X\n", o, vt);
              for (int32_t off = -0x8000; off < 0x8000; off += 4)
                  if (vm_read32(0x008D3888u + (uint32_t)off) == vt) std::printf("[six] TOC r2%s0x%X holds that vtable\n", off < 0 ? "-" : "+", off < 0 ? -off : off);
              std::fflush(stdout); } }
        if (training_active() && training_fight_scene()) bal_note_fighter((uint32_t)gpr[3]);
    }
    if (target == 0x00085CECu && training_low() > 0) {   /* health getter: the HUD reads every fighter */
        const uint32_t obj = (uint32_t)gpr[3];
        const int32_t max = (int32_t)vm_read32(obj + 0x98);
        if (max <= 0 || max > 1000000 || !training_fight_scene() || training_find(obj) >= 0) return 0;
        const int n = g_train_count;
        if (n >= 8) return 0;
        g_train[n].obj = obj; g_train[n].last_hit = 0; g_train_count = n + 1;
        vm_write32(obj + 0x90, (uint32_t)training_low()); vm_write32(obj + 0x94, (uint32_t)training_low());
        std::printf("[training] fighter 0x%08X max %d, test start at %d\n", obj, max / 100, training_low());
        return 0;
    }
    if (target != 0x00085B84u || !training_practice_rules()) return 0;   /* GT0: real KOs in a ghost match */
    const uint32_t obj = (uint32_t)gpr[3];
    const int32_t max = (int32_t)vm_read32(obj + 0x98);
    if (max <= 0 || max > 1000000) return 0;
    const int32_t cur = (int32_t)vm_read32(obj + 0x90), rec = (int32_t)vm_read32(obj + 0x94);
    const int32_t d90 = (int32_t)gpr[4], d94 = (int32_t)gpr[5];
    /* TRAINING_KO_TEST: real KOs in Training, to study the KO count */
    static const bool ko_test = exp_env("TRAINING_KO_TEST") != nullptr;
    if (ko_test) { if (d90 > 0 || d94 > 0) bal_hit(obj, gpr, cur, rec, d90, d94); return 0; }
    if (d90 > 0 && cur - d90 < 100) gpr[4] = (uint64_t)(int64_t)(cur > 100 ? cur - 100 : 0);
    if (d94 > 0 && rec - d94 < 100) gpr[5] = (uint64_t)(int64_t)(rec > 100 ? rec - 100 : 0);
    if (d90 <= 0 && d94 <= 0) return 0;   /* a heal */
    const unsigned long long now = GetTickCount64();
    /* ENHANCEMENT: the readout takes the damage the game asked for (r4 as it came in, before the cap above rewrote gpr[4]),
     * so a move's real damage shows even near the cap; the capped value stays in the log line below only. */
    if (training_fight_scene()) { const bool rr = jsp_stepper_in_replay() != 0; std::lock_guard<std::mutex> lk(g_readout_mu); g_readout.on_hit(obj, d90, now, rr); }   /* a re-run tick: counted already */
    bal_hit(obj, gpr, cur, rec, d90, d94);
    std::printf("[training] hit 0x%08X health %d (%d) damage %d (%d) -> %d (%d)\n", obj, cur, rec, d90, d94,
                (int32_t)gpr[4], (int32_t)gpr[5]);
    const int i = training_find(obj);
    if (i >= 0) { g_train[i].last_hit = now; return 0; }
    const int n = g_train_count;
    if (n < 8) {
        g_train[n].obj = obj; g_train[n].last_hit = now; g_train_count = n + 1;
        std::printf("[training] fighter 0x%08X max %d\n", obj, max / 100);
    }
    return 0;
}


/* Once per pad poll: refill whoever has been hit, 1.5 s after the combo has ended (the maintainer 11-13): the fighter stands
 * again (motion 0) and no new hit has come. The rule before, 1.5 s after the last hit, refilled a dummy that was
 * still lying on the ground, and the next hit of the combo landed on a full bar. A fighter that does not come back
 * to standing (a CPU that walks off) refills 6 s after its last hit; one whose motion was never seen, 1.5 s after. */
void training_tick()
{
    { /* KD_STUNFILE=<file> (test only): when the number in the file changes, write it to the last hit fighter's
       * build-up (health object +0x1A4) once, so the next hit shows whether that level knocks down. */
      static const char* kf = exp_env("KD_STUNFILE");
      static int last = -1; static unsigned long long t = 0;
      if (kf && g_kd_obj && GetTickCount64() - t > 200) {
          t = GetTickCount64();
          int v = -1;
          if (FILE* ff = std::fopen(kf, "r")) { if (std::fscanf(ff, "%d", &v) != 1) v = -1; std::fclose(ff); }
          if (v >= 0 && v != last) {
              last = v; vm_write32(g_kd_obj + 0x1A4, (uint32_t)v);
              if (FILE* f = bal_file()) { std::fprintf(f, "%llu kd-stun %d\n", GetTickCount64(), v); std::fflush(f); }
          }
      }
    }
    { /* KD_CLEAR=<file> (test only): mode 1 holds the hit fighter's owner +0x1B8 and -0x70 at 0, mode 2 its health
       * object +0x1AC at 0: candidates for the get-up immunity (pin3). */
      static const char* kf = exp_env("KD_CLEAR");
      static int mode = 0; static unsigned long long t = 0;
      if (kf && GetTickCount64() - t > 200) { t = GetTickCount64(); int v = 0; if (FILE* ff = std::fopen(kf, "r")) { if (std::fscanf(ff, "%d", &v) != 1) v = 0; std::fclose(ff); } mode = v; }
      if (kf && g_kd_owner && mode == 1) { vm_write32(g_kd_owner + 0x1B8, 0); vm_write32(g_kd_owner - 0x70, 0); }
      if (kf && g_kd_obj && mode == 2) vm_write32(g_kd_obj + 0x1AC, 0);
    }
    { /* OAM_RECOVER=<n> (test only): once per fight, every loaded get-up action file (dmg_recover .oam: 232 bytes,
       * OAFB, motion 200) gets n at +0x40, which holds 64 in every fighter's data. */
      static const char* e = exp_env("OAM_RECOVER");
      static bool done = false;
      if (!training_fight_scene()) done = false;
      else if (e && !done && g_kd_owner) {
          done = true;
          int n = 0;
          for (uint32_t ea = 0x40000000u; ea < 0x4CA30000u; ea += 0x10) {
              if (vm_read32(ea) != 0x4F414642u || vm_read32(ea + 4) != 2u || vm_read32(ea + 0x4C) != 0x00C8FFFFu || vm_read32(ea + 0x44) != 8u) continue;
              vm_write32(ea + 0x40, (uint32_t)std::atoi(e)); n++;
          }
          if (FILE* f = bal_file()) { std::fprintf(f, "%llu oam-recover %d files set to %d\n", GetTickCount64(), n, std::atoi(e)); std::fflush(f); }
      }
    }
    pin_dummy();
    { static bool scanned = false; static unsigned long long up = 0;   /* once per Training fight, 1 s in, before the first hit */
      if (!training_fight_scene()) { scanned = false; up = 0; }
      else if (!up) up = GetTickCount64();
      else if (!scanned && training_no_knockdown() && GetTickCount64() - up > 1000) { scanned = true; kd_flatten_all(); } }
    if (training_no_knockdown() && training_fight_scene())   /* the too-many-hits build-up (health object +0x1A4, knockdown at 150) */
        for (int i = 0; i < g_train_count; i++) vm_write32(g_train[i].obj + 0x1A4, 0);
    kd_dump(false);
    if (!training_fight_scene()) {
        g_train_count = 0; g_ntmot = 0; g_npads = 0; g_ndummy = 0; g_nundummied = 0; g_ncombo_gauge = 0; g_combo_up = false; kd_restore();
        { std::lock_guard<std::mutex> lk(g_readout_mu); g_readout.reset(); }   /* the fight is over: the next one starts blank */
        return;
    }
    const unsigned long long now = GetTickCount64();
    bool up = false;
    uint32_t combo_hits = 0;   /* the largest combo number shown (gauge class 0x00879DA0 +0x3F0), for the readout */
    for (int k = 0; k < g_ncombo_gauge; k++)
        if (vm_read32(g_combo_gauge[k]) == 0x00879DA0u && vm_read32(g_combo_gauge[k] + 0x3EC) != 0) {
            up = true;
            const uint32_t h = vm_read32(g_combo_gauge[k] + 0x3F0);
            if (h > combo_hits) combo_hits = h;
        }
    if (g_combo_up && !up) g_combo_end = now;
    g_combo_up = up;
    { /* ENHANCEMENT: the readout's combo (the gauge's up-to-down edge closes it) and vitals. Fighter health object +0x90 health,
       * +0x98 max (hundredths), +0x9C Stamina, +0xA0 its limit. ASSUMPTION: g_bal_obj[0] (the first fighter the HUD's health getter
       * noted) is Player 1 and [1] the dummy; to be confirmed in a run. */
      const bool rr = jsp_stepper_in_replay() != 0;   /* a re-run tick after a rollback (restored memory): the readout ignores it */
      std::lock_guard<std::mutex> lk(g_readout_mu);
      g_readout.on_gauge(up, combo_hits, rr);
      for (int i = 0; i < g_bal_nobj && i < jptr::kSides; i++) {
          const uint32_t o = g_bal_obj[i];
          const int32_t max = (int32_t)vm_read32(o + 0x98);
          if (max <= 0 || max > 1000000) continue;
          g_readout.set_vitals(i, (int32_t)vm_read32(o + 0x90), max, (int32_t)vm_read32(o + 0x9C), (int32_t)vm_read32(o + 0xA0), rr);
      }
    }
    for (int i = 0; i < g_train_count && training_practice_rules(); i++) {   /* GT0: no refill in a ghost match */
        const uint32_t obj = g_train[i].obj;
        const unsigned long long hit = g_train[i].last_hit;
        if (hit == 0 || up) continue;   /* 0: not hit yet; up: the combo number is still showing */
        unsigned long long ready = hit + 6000, standing = 0;
        bool known = false;
        const uint32_t mot = vm_read32(obj + 0x3C);
        const int nm = g_ntmot;
        for (int k = 0; k < nm; k++) {
            if (g_tmot[k].obj != mot) continue;
            known = true;
            if (g_tmot[k].motion == 0) { standing = g_tmot[k].since > hit ? g_tmot[k].since : hit; ready = standing + 1500; }
            break;
        }
        if (!known) ready = hit + 1500;
        if (now < ready) continue;
        const uint32_t max = vm_read32(obj + 0x98);
        if (max == 0 || max > 1000000) continue;
        if (vm_read32(obj + 0x90) < max || vm_read32(obj + 0x94) < max) {
            vm_write32(obj + 0x94, max);
            vm_write32(obj + 0x90, max);
            std::printf("[training] refill 0x%08X to %u at %llu (last hit %llu, standing again %llu%s)\n", obj, max / 100, now, hit, standing,
                        !known ? ", motion not seen" : standing ? "" : ", never stood: 6 s rule");
        }
    }
}

/* The readout's box and its two lines, inside a drawing that is open in the 1280 x 720 layout space (s is 1 there). IN-GAME ART ONLY (the
 * owner 2026-11-29): a small pause panel of the game's with the lines in its font SpFt (feat_training_menu.cpp jsp_train_readout_blit, from
 * the art read from the player's disc copy); until that art is there nothing is drawn (no Fira text, no drawn box). */
extern "C" __attribute__((weak)) int jsp_train_readout_blit(const char* l1, const char* l2);
void readout_box(const std::string& l1, const std::string& l2, float s)
{
    (void)s;
    if (jsp_train_readout_blit) jsp_train_readout_blit(l1.c_str(), l2.c_str());
}

/* ENHANCEMENT: draws the Training readout (jsp_train_readout.h) on the port overlay, in the game's menu font with its black rim on a
 * translucent dark box, as the rollback badge and the Port Settings page. Once per pad poll; redraws only when the text changed. Shown
 * only in a Training fight, never with the pause menu up, Hide HUD on or in Turn-based; anywhere else the readout's own drawing is closed. */
void readout_tick()
{
    static int gen = -1;
    static bool on = true;
    if (gen != jsp_setting_gen()) {   /* live, as FPS_COUNTER: a change in the settings applies at once */
        gen = jsp_setting_gen();
        char e[16];
        on = jptr::key_on(jsp_setting_get(jptr::kKey, e, sizeof e) ? e : nullptr);
    }
    if (vm_read32(0x0094DEC4u) < 0xBu) g_p1_can_move.store(false);   /* a menu or a loading screen: the next fight has its own intros */
    const bool show = on && training_practice_rules() && training_fight_scene() && !pause_up() && !g_set_hidehud && !g_tb_mode && g_p1_can_move.load();
    std::string l1, l2;
    /* feat_training_opts.cpp keeps its key line on the same layer for the whole fight, and each begin() clears the layer. So while its
     * line (or one of its short messages) is up, its drawing carries the readout's box too (jsp_tr_readout_draw, below): here the
     * readout only says when that drawing has to be made again (its text changed, or it is to come or go). */
    /* Another user of the layer (the settings page, version line or join prompt; the rollback message or a badge) comes first: then
     * neither the key line's drawing nor the readout is made, and the readout's own yield below runs as before. */
    const bool others = jsp_port_menu_overlay_held() || jsp_net_overlay_held();
    if (train_opt_layer && !others) {
        bool redraw;
        {
            std::lock_guard<std::mutex> lk(g_readout_mu);
            if (!training_active()) g_readout.reset();
            redraw = show != g_readout_show || (show && g_readout.changed());
            g_readout_show = show;
        }
        if (train_opt_layer(redraw ? 1 : 0)) { g_readout_drawn = false; g_readout_carried = true; return; }
        if (g_readout_carried) { g_readout_carried = false; std::lock_guard<std::mutex> lk(g_readout_mu); g_readout.invalidate(); }   /* its drawing is gone: the readout draws itself again */
    } else {
        g_readout_show = show;
        if (g_readout_carried) { g_readout_carried = false; std::lock_guard<std::mutex> lk(g_readout_mu); g_readout.invalidate(); }
    }
    {
        std::lock_guard<std::mutex> lk(g_readout_mu);
        if (!training_active()) g_readout.reset();
        /* The layer is shared with the Port Settings page, the version line and the pad-join prompt (jsp_port_menu.cpp), and with the
         * rollback glue's message line and status badges (jsp_net_game.cpp; with JSP_ROLLBACK=1 a Training fight can run under rollback,
         * e.g. the local bench). Each begin() clears the layer, so the readout yields (jptr::layer_step): while another user holds the
         * layer it neither draws nor closes, and draws again once that drawing is gone; it closes only its own drawing. */
        switch (jptr::layer_step(show, g_readout_drawn, others)) {
        case jptr::Layer::Yield: g_readout_drawn = false; g_readout.invalidate(); return;
        case jptr::Layer::Close: jsp_overlay_close(); g_readout_drawn = false; g_readout.invalidate(); return;
        case jptr::Layer::Idle: g_readout.invalidate(); return;
        case jptr::Layer::Draw: break;
        }
        if (g_readout_drawn && !jsp_overlay_active()) g_readout.invalidate();   /* someone closed the layer: draw again */
        if (!g_readout.changed()) return;
        l1 = g_readout.line1(); l2 = g_readout.line2();
    }
    if (!jsp_overlay_begin(1280, 720)) return;   /* nothing recorded as drawn: the next tick tries again */
    readout_box(l1, l2, 1.0f);
    jsp_overlay_end();
    g_readout_drawn = true;
    std::lock_guard<std::mutex> lk(g_readout_mu);
    g_readout.drawn(l1 + "\n" + l2);
}

/* Character select in Training, found by the screen tracking: the slot cursor is
 * at screen +0x38 (setup slot numbers), the screen's two copies of the setup
 * records at +0x38 and +0x168; settings panel +0x2C == 2 open, +0x9C row (1 = COM
 * Level), +0x48 the level (written through to the setup record live). */
bool on_charsel()
{
    return screen_up(g_seen_charsel, 0x0087C3D0u);
}

uint32_t charsel_cursor() { return vm_read32(g_seen_charsel.obj + 0x38); }
bool panel_up() { return screen_up(g_seen_panel, 0x0087C4A0u); }
uint32_t panel_open() { return panel_up() ? vm_read32(g_seen_panel.obj + 0x2C) : 0; }
uint32_t panel_row() { return vm_read32(g_seen_panel.obj + 0x9C); }
uint32_t panel_level() { return vm_read32(g_seen_panel.obj + 0x48); }
/* "the" panel is the first of the panels in memory: taken as Player 1's (Guess: the game makes Player 1's first; seen
 * right for Player 1 on the 2 Players screen in a scripted run; Player 2's own window was not tried) */
bool panel_first()
{
    const uint32_t o = g_seen_panel.obj; const unsigned long long now = GetTickCount64();
    for (int i = 0; i < 2; i++) if (g_panel_objs[i] && g_panel_objs[i] != o && now - g_panel_ms[i] < 300 && g_panel_objs[i] < o) return false;
    return true;
}

/* Training's slot locks: the CPU partners (slots 1 and 3) do not take part and
 * show the game's own padlock, as the opponent's slots do in Arcade (ar1
 * against cs2): setup record +0x04 flags bit 0, +0x08 state 2, +0x0C character
 * 0, +0x18 level 1, +0x20 0, also in the screen's two copies of the records.
 * Written on every poll of the screen, whichever way it was reached (from the
 * main menu, or Re-select after a match: the maintainer 10-30). A human Player 2 in a slot
 * (driver not CPU) stays free. */
bool g_locked[4] = { false, false, false, false };

extern bool g_two_players;   /* defined below: Free Battle / Training > 2 Players was chosen */
void training_lock_slots()
{
    if (!on_charsel()) return;
    const uint32_t screen = g_seen_charsel.obj;
    const uint32_t bases[3] = { 0x009540E4u, screen + 0x38, screen + 0x168 };
    const int32_t sup_id = (int32_t)vm_read32(setup_field(4, 0x0C));
    /* 208 has no pack */
    const int sup = vm_read32(setup_field(4, 0x08)) != 2 && ((sup_id >= 0 && sup_id < 42) || (sup_id >= 200 && sup_id < 214 && sup_id != 208)) ? sup_id : -1;
    if (g_tb_mode && sup >= 200 && !std::getenv("PS3_FS_ALIAS_DIR")) {
        /* port\build\JStarsRecomp.exe -> jstars\support_fighters, wherever the game was started from */
        char dir[MAX_PATH + 32] = { 0 };
        GetModuleFileNameA(nullptr, dir, MAX_PATH);
        for (int up = 0; up < 3; up++) if (char* cut = std::strrchr(dir, '\\')) *cut = 0;
        std::strcat(dir, "\\support_fighters");
        _putenv_s("PS3_FS_ALIAS_DIR", dir);
    }
    for (int k = 1; k < 4; k += 2) {
        if (vm_read32(setup_field(k, 0x00)) != 2) continue;
        /* ENHANCEMENT: Training, 2 Players: the two partner slots stay free, as in Free Battle (1 Player keeps its one against
         * one). A slot this session locked before (1 Player was chosen first) gets its padlock flag taken off again.
         * TRAIN_2P_SLOTS=0: locked as before. */
        static const bool open2p = [] { const char* e = std::getenv("TRAIN_2P_SLOTS"); return !(e && *e == '0'); }();
        if (open2p && g_two_players && !g_tb_mode) {
            if (g_locked[k]) {
                g_locked[k] = false;
                for (uint32_t base : bases) vm_write32(base + 0x2Cu * (uint32_t)k + 0x04, 0);
                std::printf("[training] slot %d free again (2 Players)\n", k);
            }
            static bool said[4] = { false, false, false, false };
            if (!said[k]) { said[k] = true; std::printf("[training] 2 Players: slot %d stays free (state %u, character %u)\n", k, vm_read32(setup_field(k, 0x08)), vm_read32(setup_field(k, 0x0C))); std::fflush(stdout); }
            continue;
        }
        if (!g_locked[k]) { g_locked[k] = true; std::printf("[training] slot %d locked\n", k); }
        for (uint32_t base : bases) {
            const uint32_t r = base + 0x2Cu * (uint32_t)k;
            vm_write32(r + 0x04, 1);
            vm_write32(r + 0x08, 2);
            vm_write32(r + 0x0C, 0);
            vm_write32(r + 0x18, 1);
            vm_write32(r + 0x20, 0);
            /* Turn-based: the chosen Support stands on the map as Player 1's partner, with no AI. The game has no
             * fighter pack for a Support-only character, so jstars\\support_fighters holds one for each (pc4). */
            if (g_tb_mode && k == 1 && sup >= 0) {
                vm_write32(r + 0x08, 0);
                vm_write32(r + 0x0C, (uint32_t)sup);
                vm_write32(r + 0x18, 0);
            }
        }
    }
}

void training_unlock_slots()
{
    for (int k = 0; k < 4; k++) { g_locked[k] = false; g_dummy[k] = false; }
    g_dummy_live = 0;
}

/* On character select: the game itself ignores Cross and Triangle on a padlocked slot,
 * and the port must not filter them: its "Return to the previous screen?" box opened
 * from such a slot takes Cross to answer (the maintainer 10-30, tp1).
 * Select (Default, which would bring them back) does nothing, and on the COM
 * Level row of a CPU 0 stars sits between 5 and 1 (the maintainer 10-30): Left from 1
 * star and Right from 5 stars give 0, Right from 0 gives 1, Left from 0 gives
 * 5. The game itself wraps 1 <-> 5, and it repeats a held direction, so the
 * port watches the level rather than single presses. */
void training_charsel(uint16_t* b, uint16_t* lx)
{
    if (g_zero_star_pending) {   /* the opponent starts as the 0-star training dummy */
        g_zero_star_pending = false;
        static const bool on = [] { const char* e = std::getenv("TRAINING_STARS_DEFAULT"); return !(e && *e == '0'); }();
        if (on && vm_read32(setup_field(2, 0x00)) == 2) {   /* slot 2 is a CPU */
            const uint32_t screen = g_seen_charsel.obj;
            const uint32_t bases[3] = { 0x009540E4u, screen + 0x38, screen + 0x168 };   /* the setup and the screen's copies */
            for (uint32_t base : bases) vm_write32(base + 0x2Cu * 2u + 0x18u, 0);   /* the game's 1 star */
            g_dummy[2] = true;                                                     /* shown and played as 0 */
            std::printf("[training] slot 2: 0 stars by default (training dummy)\n");
        }
    }
    const uint16_t LEFT = 0x0080, RIGHT = 0x0020, SELECT = 0x0001;
    static uint16_t prev_dir = 0;
    static bool hold = false;       /* swallow left/right until they are let go */
    static int want_zero = 0;       /* Right at 5 stars: polls left to see the game wrap to 1 (then 0 stars) */
    static uint32_t last_level = 0xFFFFFFFFu;
    const uint32_t cursor = charsel_cursor();
    *b &= (uint16_t)~SELECT;
    const uint16_t dir = (uint16_t)(((*b & LEFT) || *lx < 64) ? LEFT : ((*b & RIGHT) || *lx > 192) ? RIGHT : 0);
    const bool edge = dir && dir != prev_dir;
    prev_dir = dir;
    if (!dir) hold = false;
    const bool com_row = panel_open() == 2 && panel_row() == 1 &&
                         cursor >= 1 && cursor < 4 && vm_read32(setup_field((int)cursor, 0x00)) == 2;
    /* the panel flags blink for a poll while the stars change (st3), so state
     * carries over polls where the row does not read as the COM Level row */
    if (!com_row) { if (want_zero > 0) want_zero--; }
    else {
        const uint32_t level = panel_level();   /* 0-4 = 1-5 stars */
        if (g_dummy[cursor] && level != 0) g_dummy[cursor] = false;   /* the game moved on */
        if (want_zero && level == 0 && last_level == 4) {             /* 5 -> 1 just happened */
            g_dummy[cursor] = true; want_zero = 0; hold = (dir != 0);
            std::printf("[training] slot %u: 0 stars (training dummy)\n", cursor);
        }
        /* GT0: 5 stars -> Ghost -> 0 stars. Ghost only for the opponent (slot 2) and only when a ghost of that fighter is installed (else
         * the game's way as before). Left at Ghost goes back to 5 stars. */
        const bool gt_on = jsp_gt_cs_on && jsp_gt_cs_on() != 0;
        if (!hold && cursor == 2 && jsp_gt_cs_set) {
            if (gt_on && level != 4) { jsp_gt_cs_set(0); std::printf("[training] slot 2: Ghost off (no longer 5 stars)\n"); }
            else if (gt_on && dir == LEFT && edge) { jsp_gt_cs_set(0); hold = true; std::printf("[training] slot 2: Ghost off (5 stars)\n"); }
            else if (gt_on && dir == RIGHT && edge) { jsp_gt_cs_set(0); want_zero = 60; std::printf("[training] slot 2: Ghost off (on to 0 stars)\n"); }
            else if (!gt_on && level == 4 && dir == RIGHT && edge && !want_zero && jsp_gt_cs_can && jsp_gt_cs_can()) {
                jsp_gt_cs_set(1); hold = true; std::printf("[training] slot 2: Ghost\n");
            } else if (gt_on && dir) hold = true;
        }
        if (!hold) {
            if (g_dummy[cursor]) {
                if (dir == RIGHT && edge) {          /* 0 -> 1: stay on the game's 1 star */
                    g_dummy[cursor] = false; hold = true;
                    std::printf("[training] slot %u: 1 star\n", cursor);
                } else if (dir == LEFT && edge) {    /* 0 -> 5: let the game wrap 1 -> 5 */
                    g_dummy[cursor] = false;
                    std::printf("[training] slot %u: 5 stars\n", cursor);
                } else if (dir) {
                    hold = true;
                }
            } else if (dir == LEFT && level == 0) {  /* 1 -> 0, also when Left is held */
                g_dummy[cursor] = true; hold = true;
                std::printf("[training] slot %u: 0 stars (training dummy)\n", cursor);
            } else if (dir == RIGHT && level == 4 && !(jsp_gt_cs_on && jsp_gt_cs_on())) { /* 5 -> 0: the game goes to 1, the port adds 0 */
                want_zero = 60;   /* the level can change after the press is let go */
            }
        }
        if (want_zero > 0) { if (level != 4) want_zero = 0; else want_zero--; }   /* went elsewhere, or timed out */
        last_level = level;
    }
    if (hold) { *b &= (uint16_t)~(LEFT | RIGHT); *lx = 128; }
}

/* The stage select boxes slide with their scene: +0x1C is how far right of their place they are, in
 * 1280x720 pixels (732 off the screen, 0 in place). Box state +0x2C is 0 once the screen has finished
 * with them, so with no slide left they are about to go under the fade to the fight: -1.
 * The game is 2 frames ahead of the frame being drawn (screenshots tm5: the padlock at 153 with the
 * box at 406), so the pictures use the value from 2 frames ago. Runs once per drawn frame. */
int g_slide_drawn = 732;
float g_lock_white = 0.0f;   /* how far the screen has faded to white, for the padlock (0 none, 1 white) */

void stage_slide_tick()
{
    const uint32_t box = g_seen_stage_time.obj;
    union { uint32_t u; float f; } slide; slide.u = vm_read32(vm_read32(vm_read32(box + 0x28) + 4) + 0x1C);
    const int off = slide.f > 0.0f && slide.f < 2000.0f ? (int)slide.f : 0;
    static int hist[2] = { 732, 732 };
    g_slide_drawn = hist[1];
    hist[1] = hist[0];
    hist[0] = off == 0 && vm_read32(box + 0x2C) == 0 ? -1 : off;
    /* Finish fades the screen to white: the screen's state (+0x48) is 9 while it is up, 0xD on Start,
     * 0xE while it fades (500 ms, pf1) and 0xF once it is white. The padlock fades with it. */
    static unsigned long long fade_t0 = 0;
    const uint32_t state = vm_read32(g_seen_stage.obj + 0x48);
    const unsigned long long now = GetTickCount64();
    if (state == 0xE && fade_t0 == 0) fade_t0 = now;
    if (state >= 1 && state < 0xD) fade_t0 = 0;   /* 0 comes after 0xF, while the frames drawn still show the box (cf3) */
    float w = 0.0f;
    if (state == 0xF || (state == 0 && fade_t0)) w = 1.0f;
    else if (fade_t0 && now > fade_t0 + 50) w = (float)(now - fade_t0 - 50) / 500.0f;   /* the frame drawn is 2 frames behind */
    g_lock_white = w > 1.0f ? 1.0f : w;
}

/* The 0-star look: the game draws 1 lit star and 4 empty ones, so the second
 * (empty) star is copied over the first in the finished frame (1280x720
 * positions measured on screenshots cs2/cs3). */
int training_copy_rects(short (*r)[6], int max)
{
    static const bool lock_pic = [] { const char* e = std::getenv("TRAINING_LOCK_PICTURE"); return e && *e == '1'; }();
    if (lock_pic && training_active() && screen_up(g_seen_stage_time, 0x00880018u)) {   /* with the port's padlock only */
        stage_slide_tick();
        const int off = g_slide_drawn;
        if (off < 0 || 1065 + off + 24 > 1280) return 0;
        r[0][0] = (short)(1040 + off); r[0][1] = 372; r[0][2] = (short)(1065 + off); r[0][3] = 372; r[0][4] = 24; r[0][5] = 22;   /* the right arrow */
        return 1;
    }
    if (!training_active() || !on_charsel()) return 0;
    static const short k_slot_star1[4][2] = { { 0, 0 }, { 429, 237 }, { 212, 413 }, { 429, 500 } };
    int n = 0;
    for (int k = 1; k < 4 && n < max; k++) {
        if (!g_dummy[k] || vm_read32(setup_field(k, 0x18)) != 0 || vm_read32(setup_field(k, 0x08)) == 2) continue;
        const short x = k_slot_star1[k][0], y = k_slot_star1[k][1];
        r[n][0] = (short)(x + 30); r[n][1] = y; r[n][2] = x; r[n][3] = y; r[n][4] = 24; r[n][5] = 22; n++;
    }
    const uint32_t cursor = charsel_cursor();
    if (n < max && panel_open() == 2 && cursor < 4 && g_dummy[cursor] && panel_level() == 0) {
        r[n][0] = 832; r[n][1] = 281; r[n][2] = 792; r[n][3] = 281; r[n][4] = 35; r[n][5] = 35; n++;
    }
    return n;
}

/* Stage select in Training: the time limit is locked to Unlimited. The screen holds the seconds at
 * +0x78 (0 = Unlimited) and Finish copies them to the battle settings (0x0026FAA0, field +0x18). The
 * time limit box shows its own choice at +0x40. The screen keeps the focused box at +0x58
 * (0 stage, 2 music, 3 time). */
bool on_stagesel()
{
    return screen_up(g_seen_stage, 0x0087FCF8u) && screen_up(g_seen_stage_time, 0x00880018u);
}

uint32_t stage_focus() { return vm_read32(g_seen_stage.obj + 0x58); }
uint32_t stage_time() { return vm_read32(g_seen_stage_time.obj + 0x40); }
/* FIX (Discord presence): the stage for the presence. stage_focus() is the focused BOX, not a stage. The screen's chosen stage is +0x6C
 * (GAME_MAP.md: 0 Namek, 1 Hidden Leaf, 6 Temple of Athena, 11 Yoshiwara, tested; not list order). Only those confirmed ids are turned
 * into the list index of STAGES.md (jdp::stage_name); any other id gives -1, so the presence shows no stage rather than a wrong one. */
int presence_stage()
{
    switch (vm_read32(g_seen_stage.obj + 0x6C)) {
    case 11: return 0;   /* Yoshiwara Paradise */
    case 6: return 3;    /* Temple of Athena */
    case 0: return 6;    /* Planet Namek */
    case 1: return 7;    /* Hidden Leaf Village */
    default: return -1;
    }
}

/* ---------------------------------------------------------------------------
 * Impossible AI, the Impossible fight and KOs to win: Character Select and Stage Select (see g_imp_slot, g_imp_mode,
 * g_ko_win). The game wraps 5 stars -> 1 on Right and repeats a held direction, so the first Right at 5 stars is
 * swallowed until it is let go.
 * -----------------------------------------------------------------------*/
bool main_menu_open();
void impossible_charsel(uint16_t* b, uint16_t* lx)
{
    static bool was_on = false;
    const bool fb = !training_active() && vm_read32(0x00956550u) == 3 && g_imp_mode == 0;   /* the main menu's cursor row: Free Battle */
    if (!fb || !on_charsel()) {
        if (main_menu_open() && was_on) { was_on = false; for (int k = 0; k < 4; k++) g_imp_slot[k] = false; }
        return;
    }
    { static const int force = [] { const char* e = std::getenv("IMP_SLOTS"); return e ? (int)std::strtol(e, nullptr, 16) : 0; }();   /* IMP_SLOTS=<hex slot mask> (test only) */
      if (!was_on) for (int k = 1; k < 4; k++) if ((force >> k) & 1) { g_imp_slot[k] = true; was_on = true; } }   /* once per visit */
    const uint16_t LEFT = 0x0080, RIGHT = 0x0020;
    static uint16_t prev_dir = 0;
    static bool hold = false;
    const uint32_t cursor = charsel_cursor();
    const uint16_t dir = (uint16_t)(((*b & LEFT) || *lx < 64) ? LEFT : ((*b & RIGHT) || *lx > 192) ? RIGHT : 0);
    const bool edge = dir && dir != prev_dir;
    prev_dir = dir;
    if (!dir) hold = false;
    for (int k = 1; k < 4; k++)   /* a slot that is no longer a 5-star CPU loses it */
        if (g_imp_slot[k] && (vm_read32(setup_field(k, 0x00)) != 2 || vm_read32(setup_field(k, 0x18)) != 4)) {
            g_imp_slot[k] = false; std::printf("[imp] slot %d: Impossible off (no longer a 5-star CPU)\n", k); std::fflush(stdout);
        }
    const bool com_row = panel_open() == 2 && panel_row() == 1 && cursor >= 1 && cursor < 4 && vm_read32(setup_field((int)cursor, 0x00)) == 2;
    if (com_row && !hold && panel_level() == 4) {
        if (!g_imp_slot[cursor] && dir == RIGHT) {            /* 5 stars -> Impossible on a fresh press; a held Right stops at 5 stars */
            hold = true;
            if (edge) { g_imp_slot[cursor] = true; was_on = true; std::printf("[imp] slot %u: Impossible on\n", cursor); std::fflush(stdout); }
        } else if (g_imp_slot[cursor] && dir == LEFT && edge) {   /* Impossible -> 5 stars */
            g_imp_slot[cursor] = false; hold = true;
            std::printf("[imp] slot %u: Impossible off (5 stars)\n", cursor); std::fflush(stdout);
        } else if (g_imp_slot[cursor] && dir == RIGHT && edge) {  /* Impossible -> 1 star: the game wraps */
            g_imp_slot[cursor] = false;
            std::printf("[imp] slot %u: Impossible off (1 star)\n", cursor); std::fflush(stdout);
        }
    }
    if (hold) { *b &= (uint16_t)~(LEFT | RIGHT); *lx = 128; }
}

/* The orange-red stars of an Impossible CPU (toolkit 2920 tints only the yellow pixels of these rectangles, so the tint
 * follows the screens' slides and fades): the five lit stars of its slot on Character Select, the slot window's five
 * when it is open on that slot, and its row on the VS loading screen (1280x720 places). */
/* The 2 Players Character Select has a grid on each side, and its four fighter boxes sit 286 px further right and
 * 1 px lower than on the 1 Player screen (measured: a slot's stars at x 717 / y 240 and 503 against 431 /
 * 239 and 502). It is that screen when a slot is Player 2's (setup record +0x14 = 1); Arcade with 2 Players keeps the
 * 1 Player screen (its partner slot stays 2 there). */
bool charsel_two_layout() { for (int k = 0; k < 6; k++) if (vm_read32(setup_field(k, 0x14)) == 1u) return true; return false; }
const short k_cs2_dx = 286, k_cs2_dy = 1;

int impossible_tint_rects(short (*r)[4], float (*rgb)[3], int max)
{
    if (training_active()) {   /* GT0: the Ghost slot's five lit stars on Training's Character Select, tinted blue */
        if (!(jsp_gt_cs_on && jsp_gt_cs_on()) || !on_charsel() || max < 1) return 0;
        static const short k_slot2_star1[2] = { 212, 413 };
        const bool two = charsel_two_layout();
        int n = 0;
        r[n][0] = (short)(k_slot2_star1[0] - 2 + (two ? k_cs2_dx : 0)); r[n][1] = (short)(k_slot2_star1[1] - 1 + (two ? k_cs2_dy : 0)); r[n][2] = 5 * 30 + 2; r[n][3] = 24;
        rgb[n][0] = 0.40f; rgb[n][1] = 0.70f; rgb[n][2] = 1.0f; n++;
        const uint32_t cursor = charsel_cursor();
        if (n < max && panel_open() == 2 && cursor == 2 && panel_level() == 4 && (!two || panel_first())) {
            r[n][0] = (short)(790 + (two ? -635 : 0)); r[n][1] = (short)279; r[n][2] = 5 * 40 + 2; r[n][3] = 39;
            rgb[n][0] = 0.40f; rgb[n][1] = 0.70f; rgb[n][2] = 1.0f; n++;
        }
        return n;
    }
    if (!on_charsel()) {   /* the VS screen's classes keep getting calls while it fades to white and the tips come in; the scene step is 4 only while it shows */
        if (GetTickCount64() - g_vs_screen_ms > 400 || vm_read32(0x0094DEC4u) != 4) return 0;
        static const short k_vs_star[4][2] = { { 368, 459 }, { 368, 560 }, { 983, 459 }, { 983, 559 } };
        int n = 0;
        for (int k = 1; k < 4 && n < max; k++) {
            if (!g_imp_slot[k]) continue;
            /* the rows slide in from the right by about one star while they fade in: the rectangle reaches 60 px further right */
            /* a side with one fighter shows its row in the middle (blue alone: its stars at y 523) */
            const bool alone = k == 2 && vm_read32(setup_field(3, 0x08)) == 2u;
            r[n][0] = (short)(k_vs_star[k][0] - 20); r[n][1] = (short)((alone ? 521 : k_vs_star[k][1]) - 2); r[n][2] = 20 + 176 + 60; r[n][3] = 37;
            rgb[n][0] = 1.0f; rgb[n][1] = 0.36f; rgb[n][2] = 0.30f; n++;
        }
        return n;
    }
    static const short k_slot_star1[4][2] = { { 0, 0 }, { 429, 237 }, { 212, 413 }, { 429, 500 } };
    int n = 0;
    const bool two = charsel_two_layout();   /* the 2 Players screen: the boxes stand further right (before this, the stars stayed yellow there) */
    const short dx = two ? k_cs2_dx : 0, dy = two ? k_cs2_dy : 0;
    for (int k = 1; k < 4 && n < max; k++) {
        if (!g_imp_slot[k]) continue;
        r[n][0] = (short)(k_slot_star1[k][0] - 2 + dx); r[n][1] = (short)(k_slot_star1[k][1] - 1 + dy); r[n][2] = 5 * 30 + 2; r[n][3] = 24;
        rgb[n][0] = 1.0f; rgb[n][1] = 0.36f; rgb[n][2] = 0.30f; n++;
    }
    const uint32_t cursor = charsel_cursor();
    if (n < max && panel_open() == 2 && cursor >= 1 && cursor < 4 && g_imp_slot[cursor] && panel_level() == 4 && (!two || panel_first())) {
        /* the settings window's five stars; on the 2 Players screen Player 1's window stands on the left, over its grid (measured) */
        r[n][0] = (short)(790 + (two ? -635 : 0)); r[n][1] = (short)279; r[n][2] = 5 * 40 + 2; r[n][3] = 39;
        rgb[n][0] = 1.0f; rgb[n][1] = 0.36f; rgb[n][2] = 0.30f; n++;
    }
    return n;
}

/* The Impossible fight's window and Character Select rules. When Free Battle's Character Select opens, a window asks
 * "Free Battle" or "Impossible". In the Impossible fight, on every poll of Character Select: Player 4 and both Support
 * slots are padlocked (written to the setup records and the screen's two copies, as Training's locks are), the
 * opponent's slot (2) is a CPU shown at 5 stars and played at Impossible, the partner (slot 1) can be a CPU of up to
 * 5 stars or padlocked with Select for a 1 vs 1. With 2 Players the game gives Player 2 the blue leader slot (record
 * +0x14: 0 Player 1, 1 Player 2, 2 CPU), the Impossible CPU's: Player 2 becomes the partner on red instead.
 * Test switches: IMP_MODE=1 the fight without the window, IMP_NO_PARTNER=1 a 1 vs 1, SETUP_LOG=1 the slot records. */
void imp_mode_tick(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (port != 0) return;
    static int state = 0;              /* 0 idle, 1 the window, 3 release */
    static bool was_cs = false;
    static uint16_t prev = 0, prev_dir = 0;
    const uint16_t CROSS = 0x4000, CIRCLE = 0x2000, LEFT = 0x0080, RIGHT = 0x0020, SELECT = 0x0001;
    const uint16_t cur = *b, pressed = (uint16_t)(cur & ~prev);
    prev = cur;
    { static const bool sl = std::getenv("SETUP_LOG") != nullptr; static unsigned long long t = 0, tf = 0;
      const unsigned long long now = GetTickCount64();
      const uint32_t w0 = vm_read32(0x008D3888u - 0x7A90u);
      const uint32_t world = (w0 >= 0x00010000u && w0 < 0x30000000u) ? vm_read32(w0) : 0u;
      if (sl && !on_charsel() && !on_stagesel() && world >= 0x10000000u && world < 0x20000000u && now - tf >= 5000) { tf = now;
          std::printf("[setup] fight units:");   /* battle unit +0x20: 1 a player, 3 a CPU */
          for (uint32_t k = 0; k < 4; k++) { const uint32_t rec = world + 0x60u + 0x94u * k; std::printf(" unit %u ctrl %u team %u |", k, vm_read32(rec + 0x20), vm_read32(rec + 0x0C)); }
          std::printf("\n"); std::fflush(stdout); }
      if (sl && (on_charsel() || on_stagesel()) && now - t >= 2000) { t = now;
          for (int k = 0; k < 4; k++) { const uint32_t r = setup_field(k, 0);
              std::printf("[setup] slot %d: +00 %u +04 %u +08 %u char %u team %u +14 %u stars %u\n", k, vm_read32(r), vm_read32(r + 4), vm_read32(r + 8),
                          vm_read32(r + 0x0C), vm_read32(r + 0x10), vm_read32(r + 0x14), vm_read32(r + 0x18)); }
          std::fflush(stdout); } }
    if (main_menu_open()) { if (g_imp_mode) { std::printf("[impmode] main menu: mode off\n"); std::fflush(stdout); } g_imp_mode = 0; g_imp_no_partner = false; state = 0; was_cs = false; return; }
    const bool fb = !training_active() && vm_read32(0x00956550u) == 3 && !g_auto.on;
    const bool cs = on_charsel();
    if (fb && cs && !was_cs && state == 0 && g_imp_mode == 0 && mp_on()) {   /* Battle Modes page: the row said which */
        if (g_mp_entry == 2) { g_imp_mode = 1; std::printf("[impmode] Impossible 2 vs 1 (Battle Modes page)\n"); std::fflush(stdout); }
    } else
    if (fb && cs && !was_cs && state == 0 && g_imp_mode == 0 &&
        cellOskDialog_choice_open(mpw(0, jml::MENU_CHOOSE_FIGHT, mpl(jml::MENU_CHOOSE_FIGHT, jml::MENU_FREE_BATTLE, jml::MENU_IMPOSSIBLE)),
                                  mpw(1, jml::MENU_FREE_BATTLE, mpl(jml::MENU_CHOOSE_FIGHT, jml::MENU_FREE_BATTLE, jml::MENU_IMPOSSIBLE)), mpw(2, jml::MENU_IMPOSSIBLE, mpl(jml::MENU_CHOOSE_FIGHT, jml::MENU_FREE_BATTLE, jml::MENU_IMPOSSIBLE)))) { state = 1; prev_dir = 0; }
    was_cs = cs;
    if (state == 1) {
        if (!cellOskDialog_overlay_active()) {
            const int r = cellOskDialog_confirm_poll();   /* 0 the right button, 1 the left, else backed out */
            g_imp_mode = r == 0 ? 1 : 0; state = 3;
            std::printf("[impmode] %s\n", g_imp_mode ? "Impossible 2 vs 1" : "Free Battle"); std::fflush(stdout);
        } else {
            const uint16_t dir = (uint16_t)(((cur & LEFT) || *lx < 64) ? LEFT : ((cur & RIGHT) || *lx > 192) ? RIGHT : 0);
            if (dir && dir != prev_dir) cellOskDialog_overlay_key(dir == LEFT ? 0x25u : 0x27u);
            prev_dir = dir;
            if (pressed & CROSS) cellOskDialog_overlay_key(0x0Du);
            if (pressed & CIRCLE) cellOskDialog_overlay_key(0x1Bu);
        }
        *b = 0; *lx = 128; *ly = 128;
        return;
    }
    if (state == 3) { if (cur == 0) state = 0; else { *b = 0; return; } }
    { static const int forced = [] { const char* e = std::getenv("IMP_MODE"); return e ? std::atoi(e) : 0; }();   /* test only */
      static const bool np = std::getenv("IMP_NO_PARTNER") != nullptr;
      if (forced && cs && !g_imp_mode && vm_read32(0x00956550u) == 3 && !training_active()) { g_imp_mode = 1; g_imp_no_partner = np; std::printf("[impmode] Impossible 2 vs 1 (test switch)%s\n", np ? ", no partner" : ""); std::fflush(stdout); } }
    if (!g_imp_mode || !cs) return;
    if ((pressed & SELECT) && charsel_cursor() == 1 && vm_read32(setup_field(1, 0x14)) != 1u) {   /* not Player 2's slot */
        g_imp_no_partner = !g_imp_no_partner;
        std::printf("[impmode] partner %s\n", g_imp_no_partner ? "off (1 vs 1)" : "on"); std::fflush(stdout);
    }
    *b = (uint16_t)(*b & ~SELECT);
    const uint32_t screen = g_seen_charsel.obj;
    const uint32_t bases[3] = { 0x009540E4u, screen + 0x38, screen + 0x168 };
    const bool two_p = vm_read32(setup_field(2, 0x14)) == 1u || vm_read32(setup_field(1, 0x14)) == 1u;
    { static bool said = false; if (two_p && !said) { said = true; std::printf("[impmode] 2 Players: Player 2 is the partner (slot 1), slot 2 stays the CPU's\n"); std::fflush(stdout); } }
    for (uint32_t base : bases) {
        auto lock = [&](int k) { const uint32_t r = base + 0x2Cu * (uint32_t)k;
            vm_write32(r + 0x04, 1); vm_write32(r + 0x08, 2); vm_write32(r + 0x0C, 0); vm_write32(r + 0x18, 1); vm_write32(r + 0x20, 0); };
        lock(3);
        for (int k = 4; k < 6; k++) vm_write32(base + 0x2Cu * (uint32_t)k + 0x08, 2);
        if (two_p) {
            vm_write32(base + 0x2Cu + 0x14, 1);                                         /* Player 2 on slot 1 */
            if (vm_read32(base + 0x2Cu + 0x04) == 1) { vm_write32(base + 0x2Cu + 0x04, 0); vm_write32(base + 0x2Cu + 0x08, 1); }
        } else if (g_imp_no_partner) lock(1);
        else if (vm_read32(base + 0x2Cu + 0x04) == 1) vm_write32(base + 0x2Cu + 0x04, 0);   /* unlocked again */
        const uint32_t s2 = base + 0x2Cu * 2u;
        vm_write32(s2 + 0x14, 2);                 /* a CPU's slot, never a player's */
        vm_write32(s2 + 0x00, 2);                 /* CPU */
        vm_write32(s2 + 0x18, 4);                 /* shown as 5 stars; plays as Impossible */
    }
    g_imp_slot[2] = true; g_imp_slot[1] = false;
}

/* KOs to win on Free Battle's Stage Select: L1 / R1 change it (the presses are kept from the game), 1 to 5. Fixed in
 * the Impossible fight (red 1, blue 2). Called before the auto-pilot, which drives the pad on Stage Select. */
void ko_stagesel(uint16_t* b)
{
    static bool was = false;
    const bool fb = on_stagesel() && !training_active() && vm_read32(0x00956550u) == 3;
    if (on_stagesel() && !was) { g_ko_fb = fb;
        if (fb && g_imp_mode) { std::printf("[ko] Stage Select (Impossible fight): fixed, red 1 KO to win, blue 2\n"); std::fflush(stdout); }
        else if (fb) { std::printf("[ko] Stage Select (Free Battle): %d KOs to win\n", (int)g_ko_win); std::fflush(stdout); } }
    was = on_stagesel();
    if (!fb) return;
    static uint16_t prev = 0;
    const uint16_t L1 = 0x0400, R1 = 0x0800;
    const uint16_t pressed = (uint16_t)(*b & ~prev);
    prev = *b;
    if (g_imp_mode) { *b = (uint16_t)(*b & ~(L1 | R1)); return; }
    if ((pressed & L1) && g_ko_win > 1) { g_ko_win = g_ko_win - 1; std::printf("[ko] %d KOs to win\n", (int)g_ko_win); std::fflush(stdout); }
    if ((pressed & R1) && g_ko_win < 5) { g_ko_win = g_ko_win + 1; std::printf("[ko] %d KOs to win\n", (int)g_ko_win); std::fflush(stdout); }
    *b = (uint16_t)(*b & ~(L1 | R1));
}
/* The KOs-to-win line under the Time Limit box (between it and the portraits), drawn at twice its size, sliding and fading
 * with the screen (stage_slide_tick, as the padlock does). */
const uint32_t* ko_stamp(short* x, short* y, short* w, short* h, short* show_w, short* show_h)
{
    if (training_active() || !on_stagesel() || vm_read32(0x00956550u) != 3) return nullptr;
    stage_slide_tick();
    const int off = g_slide_drawn;
    const int SW = 300, SH = 22, X0 = 725, Y0 = 412;   /* shown size and place in 1280x720 (centred under the Time Limit box) */
    if (off < 0 || X0 + off >= 1280 || g_lock_white >= 1.0f) return nullptr;
    const int W = SW * 2, H = SH * 2;
    static uint32_t out[600 * 44];
    static int drawn = -1;
    const bool fixed = g_imp_mode != 0;
    if (drawn != (fixed ? 100 : g_ko_win)) {
        drawn = fixed ? 100 : g_ko_win;
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bm && bits) {
            HGDIOBJ old = SelectObject(dc, bm);
            uint32_t* p = (uint32_t*)bits;
            for (int i = 0; i < W * H; i++) p[i] = 0x00262A2Au;   /* the boxes' dark grey */
            for (int i = 0; i < W; i++) { p[i] = 0x00606060u; p[(H - 1) * W + i] = 0x00606060u; }
            SetBkMode(dc, TRANSPARENT);
            HFONT f = CreateFontW(40, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            HGDIOBJ oldf = SelectObject(dc, f);
            RECT rc = { 0, 0, W, H };
            wchar_t txt[48];
            if (fixed) swprintf(txt, 48, L"KOs to win   Red 1   Blue 2");   /* the Impossible fight: fixed, no L1 / R1 */
            else {
                SetTextColor(dc, RGB(150, 150, 150));
                DrawTextW(dc, L"  L1", -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
                DrawTextW(dc, L"R1  ", -1, &rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
                swprintf(txt, 48, L"KOs to win   \x25C0  %d  \x25B6", (int)g_ko_win);
            }
            SetTextColor(dc, RGB(255, 255, 255));
            DrawTextW(dc, txt, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, oldf); DeleteObject(f);
            GdiFlush();
            for (int i = 0; i < W * H; i++) { const uint32_t c = p[i]; out[i] = 0xFF000000u | ((c & 0xFF) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFF); }
            SelectObject(dc, old); DeleteObject(bm);
        }
        DeleteDC(dc);
    }
    *x = (short)(X0 + off); *y = Y0; *w = (short)W; *h = (short)H; *show_w = (short)SW; *show_h = (short)SH;
    if (g_lock_white <= 0.0f) return out;
    static uint32_t faded[600 * 44];
    const uint32_t k = (uint32_t)(g_lock_white * 256.0f);
    for (int i = 0; i < W * H; i++) {
        uint32_t c = 0xFF000000u;
        for (int sft = 0; sft < 24; sft += 8) c |= ((((out[i] >> sft) & 255) * (256 - k) + 255 * k) >> 8) << sft;
        faded[i] = c;
    }
    return faded;
}

void stage_lock(uint16_t* b, uint16_t* lx)
{
    if (!on_stagesel()) return;
    /* GT0: a ghost match keeps the game's standard 300 s (choice 1 of the box's table at 0x00765CA4), locked the same way */
    const int secs = jsp_gt_stage_time ? jsp_gt_stage_time() : 0;
    vm_write32(g_seen_stage.obj + 0x78, (uint32_t)(secs > 0 ? 300 : 0));
    vm_write32(g_seen_stage_time.obj + 0x40, secs > 0 ? 1u : 0u);
    /* The game's own lock, as Victory Road shows it: the Time Limit box's word +0x38 = 1 draws the gold padlock
     * badge on the box (Victory Road vs Free Battle dumps, bench\exp\stage-dumps; poke runs pokeB/pokeC). */
    vm_write32(g_seen_stage_time.obj + 0x38, 1);
    const uint16_t CROSS = 0x4000, LEFT = 0x0080, RIGHT = 0x0020;
    if (stage_focus() == 3) {   /* the time limit can't be opened or changed */
        *b = (uint16_t)(*b & ~(CROSS | LEFT | RIGHT));
        *lx = 128;
    }
}

/* The padlock on the time limit box, 24x24, on a dark badge that covers the left arrow. */
/* FPS_COUNTER=1 ("FPS counter" in the launcher, the maintainer 11-04): the game's own frames per second (its flips, as the
 * window title counts them), small in the bottom-left corner. White on a dark box, drawn at twice the shown size so
 * it stays sharp; redrawn when the number changes, counted over the last second. */
extern "C" unsigned cellGcm_flip_request_count(void);
const uint32_t* fps_stamp(short* x, short* y, short* w, short* h, short* show_w, short* show_h)
{
    const int W = 136, H = 44;
    static uint32_t out[136 * 44];
    static unsigned long long t0 = 0;
    static unsigned f0 = 0;
    static int fps = -1, drawn = -2;
    const unsigned long long now = GetTickCount64();
    const unsigned flips = cellGcm_flip_request_count();
    /* Hidden through the logos and the opening movie (scene steps 0-2, then 3 for the black moment between): it comes
     * with the title screen (step 4, title1/title2 runs), fading in from black over half a second as the title does,
     * and stays from then on. */
    static unsigned long long shown_at = 0;
    if (!shown_at) {
        if (vm_read32(0x0094DEC4u) != 4) return nullptr;
        shown_at = now;
    }
    if (t0 == 0) { t0 = now; f0 = flips; }
    if (now - t0 >= 1000) { fps = (int)((flips - f0) * 1000ull / (now - t0)); t0 = now; f0 = flips; }
    if (drawn != fps) {
        drawn = fps;
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H;
        bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bm && bits) {
            HGDIOBJ old = SelectObject(dc, bm);
            uint32_t* p = (uint32_t*)bits;
            for (int i = 0; i < W * H; i++) p[i] = 0x00181818u;
            SetBkMode(dc, TRANSPARENT);
            HFONT f = CreateFontW(34, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            HGDIOBJ oldf = SelectObject(dc, f);
            wchar_t txt[24];
            if (fps < 0) swprintf(txt, 24, L"FPS --"); else swprintf(txt, 24, L"FPS %d", fps);
            SetTextColor(dc, RGB(255, 255, 255));
            RECT rc = { 0, 0, W, H };
            DrawTextW(dc, txt, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(dc, oldf); DeleteObject(f);
            GdiFlush();
            for (int i = 0; i < W * H; i++) {
                const uint32_t c = p[i];
                out[i] = 0xFF000000u | ((c & 0xFF) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFF);
            }
            SelectObject(dc, old);
            DeleteObject(bm);
        }
        DeleteDC(dc);
    }
    *x = 8; *y = 720 - 8 - 22; *w = (short)W; *h = (short)H; *show_w = 68; *show_h = 22;
    if (now - shown_at >= 500) return out;
    static uint32_t fading[136 * 44];   /* the picture scaled toward black: the stamp has no transparency */
    const uint32_t k = (uint32_t)((now - shown_at) * 256 / 500);
    for (int i = 0; i < W * H; i++) {
        uint32_t c = 0xFF000000u;
        for (int sft = 0; sft < 24; sft += 8) c |= ((((out[i] >> sft) & 255) * k) >> 8) << sft;
        fading[i] = c;
    }
    return fading;
}

/* FPS_COUNTER, live: on = the stamp hook is installed, off = removed. Called at start and from the pad filter (cheap: one atomic read). */
void fps_counter_apply()
{
    static int fgen = -1;
    if (fgen == jsp_setting_gen()) return;
    fgen = jsp_setting_gen();
    char e[16];
    const bool on = jsp_setting_get("FPS_COUNTER", e, sizeof e) && e[0] && e[0] != '0';
    g_rsx_stamp2 = on ? fps_stamp : nullptr;
}

const uint32_t* stage_lock_stamp(short* x, short* y, short* w, short* h, short* show_w, short* show_h)
{
    if (const uint32_t* ko = ko_stamp(x, y, w, h, show_w, show_h)) return ko;
    if (const uint32_t* menu = tb_stamp(x, y, w, h, show_w, show_h)) return menu;
    if (!training_active() || !on_stagesel()) return nullptr;
    /* the game draws its own lock badge now (stage_lock); TRAINING_LOCK_PICTURE=1: the port's padlock as before */
    static const bool pic = [] { const char* e = std::getenv("TRAINING_LOCK_PICTURE"); return e && *e == '1'; }();
    if (!pic) return nullptr;
    static uint32_t px[24 * 24];
    static bool made = false;
    if (!made) {
        made = true;
        const uint32_t badge = 0xFF2A2626u, gold = 0xFF43BEE8u, dark = 0xFF1A1616u;   /* RGBA bytes, little-endian */
        for (int j = 0; j < 24; j++) for (int i = 0; i < 24; i++) {
            uint32_t c = badge;
            const int dx = i - 12;
            if (j >= 11 && j <= 20 && i >= 5 && i <= 18) c = gold;                     /* body */
            const int d2 = dx * dx + (j - 10) * (j - 10);
            if (j <= 10 && d2 >= 16 && d2 <= 36) c = gold;                              /* shackle */
            if (j >= 10 && j <= 11 && (i == 6 || i == 7 || i == 16 || i == 17)) c = gold;
            if (dx * dx + (j - 14) * (j - 14) <= 3) c = dark;                           /* keyhole */
            if (j >= 15 && j <= 18 && dx >= -1 && dx <= 0) c = dark;
            px[j * 24 + i] = c;
        }
    }
    const int off = g_slide_drawn;
    if (off < 0 || 674 + off >= 1280 || g_lock_white >= 1.0f) return nullptr;
    *x = (short)(674 + off); *y = 371; *w = 24; *h = 24; *show_w = 24; *show_h = 24;
    if (g_lock_white <= 0.0f) return px;
    static uint32_t faded[24 * 24];   /* the game fades to white, so each colour moves toward white */
    const uint32_t k = (uint32_t)(g_lock_white * 256.0f);
    for (int i = 0; i < 24 * 24; i++) {
        uint32_t c = 0xFF000000u;
        for (int sft = 0; sft < 24; sft += 8) c |= ((((px[i] >> sft) & 255) * (256 - k) + 255 * k) >> 8) << sft;
        faded[i] = c;
    }
    return faded;
}

/* Turn-based always fights on Namek. The screen's stage is +0x6C (0 Namek, st5). The list starts on Yoshiwara
 * and Namek is 6 to the right (STAGES.md), so it presses through like a player: Cross, Right 6 times, Cross. +0x2E4
 * isn't safe to write: on a later visit it held a pointer (st5). If +0x6C still isn't 0, it is written directly,
 * which gives the right fight even if the picture on this screen is left behind. After that the list won't open. */
void tb_stage(uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (!kExp) return;   /* experiment */
    static int phase = 0, rights = 0; static unsigned long long t = 0; static bool was = false;
    if (!g_tb_mode || !on_stagesel()) { was = false; return; }
    const unsigned long long now = GetTickCount64();
    const uint16_t CROSS = 0x4000, RIGHT = 0x0020;
    const uint32_t stage = g_seen_stage.obj + 0x6C;
    if (!was) { was = true; phase = 0; rights = 0; t = now; }
    if (phase >= 5) { if (stage_focus() == 0) *b = (uint16_t)(*b & ~CROSS); return; }
    *b = 0; *lx = 128; *ly = 128;
    const unsigned long long since = now - t;
    switch (phase) {
    case 0: {   /* coming back through Re-select it is already Namek, with the focus on the BGM box */
        if (since <= 1500) break;
        if (vm_read32(stage) == 0) { phase = 5; std::printf("[tb] stage set to Namek\n"); std::fflush(stdout); break; }
        const uint32_t focus = stage_focus();
        if (focus == 0) { phase = 1; t = now; }
        else if (since % 500 < 120) *b = focus == 3 ? 0x0010 : 0x0080;   /* Up, Left */
        break; }
    case 1:
        *b = CROSS;
        if (since > 200) { phase = 2; t = now; }
        break;
    case 2:
        if (since > 500 && since < 620) *b = RIGHT;
        if (since >= 780) { t = now - 280; if (++rights == 6) { phase = 3; t = now; } }
        break;
    case 3:
        if (since > 400) *b = CROSS;
        if (since > 600) { phase = 4; t = now; }
        break;
    default:
        if (since > 500) {
            const uint32_t got = vm_read32(stage);
            if (got != 0) vm_write32(stage, 0);
            phase = 5;
            std::printf("[tb] stage set to Namek%s\n", got != 0 ? " directly" : ""); std::fflush(stdout);
        }
        break;
    }
}

/* Training's list gets a third row above 1 Player. The cursor is counted from the bottom (2 Players 0,
 * 1 Player 1), held in a list widget at menu +0x90: +0 rows, +4 cursor, +8 rows shown, +0xC top, +0x10 bottom.
 * Cross on the new row starts 1 Player with the mode on. */
void tb_list_rows(uint16_t b)
{
    if (!kExp) return;   /* experiment */
    static uint16_t prev = 0;
    const uint16_t pressed = (uint16_t)(b & ~prev);
    prev = b;
    /* TURN_BASED=1 brings the row back; parked until the maintainer continues with the mode (11-02) */
    static const bool tb_on = [] { const char* e = exp_env("TURN_BASED"); return e && *e == '1'; }();
    if (!g_training_mode || !tb_on) g_tb_mode = false;
    const int want = g_training_mode && tb_on ? 3 : 2;
    g_jstars_fb_rows = want;
    if (!screen_up(g_seen_main, 0x0087D600u)) return;
    const uint32_t w = g_seen_main.obj + 0x90;
    if ((int)vm_read32(w) != want) {
        vm_write32(w, (uint32_t)want); vm_write32(w + 8, (uint32_t)want); vm_write32(w + 0xC, 0); vm_write32(w + 0x10, (uint32_t)(want - 1));
        if ((int)vm_read32(w + 4) >= want) { vm_write32(w + 4, 1); vm_write32(0x008E63E8u, 1); }
    }
    if (!g_training_mode || !tb_on || vm_read32(0x0095654Cu) != 2 || !(pressed & 0x4000)) return;
    const bool row = vm_read32(w + 4) == 2;
    g_tb_mode = row;
    if (row) { vm_write32(w + 4, 1); vm_write32(0x008E63E8u, 1); std::printf("[tb] Turn-based chosen\n"); std::fflush(stdout); }
}

int force_me = -1, force_opp = -1, force_sup = -1;

/* AUTO_FIGHT="<me> <opponent> <support> [stage]" (test only): the game walks itself from
 * boot into a Training fight with those picks, pressing what a player would press.
 * Off in normal play. */

void auto_log(const char* what)
{
    std::printf("[auto] %s at %.1f s\n", what, (GetTickCount64() - g_auto.t0) / 1000.0);
    std::fflush(stdout);
}

void auto_press(uint16_t button, unsigned long long now, unsigned hold_ms, unsigned every_ms)
{
    if (now - g_auto.t >= every_ms) { g_auto.t = now; g_auto.button = button; g_auto.press_until = now + hold_ms; }
}

void auto_fight(uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    /* In the Features build too since 11-10 (the maintainer: test with the auto-pilot from now on); it only runs when
     * AUTO_FIGHT or AUTO_MENU is set (Test Fight v19.bat, bench), never in normal play. */
    static bool read = false;
    static int menu_row = -1;
    if (!read) {
        read = true;
        if (const char* e = std::getenv("AUTO_FIGHT")) {
            int me = -1, opp = -1, sup = -1, stage = -1;
            if (std::sscanf(e, "%d %d %d %d", &me, &opp, &sup, &stage) >= 3) {
                force_me = me; force_opp = opp; force_sup = sup;
                g_auto.on = true; g_auto.stage = stage; g_auto.t0 = GetTickCount64();
                auto_log("started");
            }
        }
        /* AUTO_MENU="<row>" (test only): the same walk, stopping on that main menu row (from 0)
         * and handing the pad back. Off in normal play. */
        if (const char* e = std::getenv("AUTO_MENU")) {
            /* AUTO_MENU=title (test only, demo-fight speed tests): the same walk through the logos and the opening
             * movie, stopping when the title screen is up (scene 3; scene 2 is the opening movie, which Cross skips),
             * so the game's attract demo starts by itself. menu_row -2 marks it. */
            menu_row = (std::strcmp(e, "title") == 0) ? -2 : std::atoi(e);
            g_auto.on = true; g_auto.t0 = GetTickCount64();
            auto_log("started");
        }
    }
    if (!g_auto.on) return;
    const uint16_t CROSS = 0x4000, START = 0x0008, DOWN = 0x0040;
    const unsigned long long now = GetTickCount64();
    { static uint32_t last_scene = 0xFFFFFFFFu, last_screen = 0xFFFFFFFFu;
      const uint32_t scene = vm_read32(0x0094DEC4u), screen = vm_read32(0x0095654Cu);
      if (scene != last_scene || screen != last_screen) {
          last_scene = scene; last_screen = screen;
          std::printf("[auto] scene %X screen %X at %.1f s\n", scene, screen, (now - g_auto.t0) / 1000.0);
          std::fflush(stdout);
      } }
    const bool menu = main_list_open();
    { static int last_step = -1; static unsigned long long step_t = 0, said_t = 0;   /* a step that does not move on shows in the log */
      if (g_auto.step != last_step) { last_step = g_auto.step; step_t = said_t = now; }
      else if (now - said_t >= 15000) { said_t = now;
          std::printf("[auto] still at step %d after %.0f s (character select %d, stage select %d, main menu %d)\n",
                      g_auto.step, (now - step_t) / 1000.0, (int)on_charsel(), (int)on_stagesel(), (int)menu);
          std::fflush(stdout); } }
    /* AUTO_FB: Player 1 is a CPU too, so all four fight (AUTO_FB_P1=1 keeps Player 1 on the pad). Written on every poll
     * from character select until the fight starts: on character select alone it did not hold (Player 1 stood still). */
    if (g_auto.step >= 3 && std::getenv("AUTO_FB")) {
        static int p1cpu = -1;
        if (p1cpu < 0) { const char* p1 = std::getenv("AUTO_FB_P1"); p1cpu = (p1 && p1[0] == '1') ? 0 : 1; }
        /* The setup word only until the first fight HUD: the pilot's host-side state is not rolled back, so a write in or after a rollback
         * match's fight lands at a different tick on each peer (a loopback match "desynced" on the setup table when the fight ended, 2026-11-21). */
        static bool fb_fought = false;
        if (fight_hud_up()) fb_fought = true;
        if (p1cpu) { if (!fb_fought) vm_write32(setup_field(0, 0x00), 2);
                     if (g_auto.step >= 4) {   /* battle world unit 0 +0x20: 1 on Player 1's unit, 3 on the CPU units (six dump) */
                         const uint32_t w = vm_read32(vm_read32(0x008D3888u - 0x7A90u));
                         if (w > 0x10000u && w < 0xF0000000u && vm_read32(w + 0x60u + 0x20u) == 1u) vm_write32(w + 0x60u + 0x20u, 3u);
                     } }
    }
    switch (g_auto.step) {
    case 0:   /* movie, title, save dialog: Cross until the main menu is up */
        if (menu_row == -2 && vm_read32(0x0094DEC4u) == 3u) {   /* AUTO_MENU=title: the title screen is up */
            g_auto.press_until = 0; g_auto.button = 0;
            g_auto.on = false;
            auto_log("title screen reached");
            return;
        }
        if (menu_row == -2 && vm_read32(0x0094DEC4u) == 2u) {   /* the opening movie: one Cross skips it; no more presses, */
            static unsigned long long t_skip = 0;               /* or one is still down when the title comes up */
            if (!t_skip || now - t_skip > 6000) { t_skip = now; g_auto.t = now; g_auto.button = CROSS; g_auto.press_until = now + 120; }
            break;
        }
        if (menu) { g_auto.step = 1; g_auto.t = now; g_auto.press_until = 0; auto_log("main menu"); break; }
        /* Left and Cross in turn: with no save yet the game asks first, and Left then Cross goes on to the main
         * menu without making one (the maintainer 11-04); on the title and with a save, Left is just another button. */
        if (now - g_auto.t0 > 3000 && now - g_auto.t >= 1000) {
            static bool left = false;
            auto_press(left ? (uint16_t)0x0080 : CROSS, now, 120, 1000);
            left = !left;
        }
        break;
    case 1:   /* down to Free Battle, then in, as Training */
        if (now - g_auto.t < 400) break;
        if (!menu) break;
        if (menu_row >= 0) {
            if ((int)vm_read32(0x00956550u) != menu_row) { auto_press(DOWN, now, 80, 300); break; }
            g_auto.on = false;
            auto_log("menu row reached");
            return;
        }
        if (vm_read32(0x00956550u) != 3) { auto_press(DOWN, now, 80, 300); break; }
        /* AUTO_FB="<my partner> <opponent's partner>" (test only): a 2 vs 2 Free Battle instead of Training, for
         * repeatable heavy speed tests. */
        if (!std::getenv("AUTO_FB")) g_training_mode = true;
        for (int k = 0; k < 4; k++) g_dummy[k] = false;
        g_auto.step = 2; g_auto.t = now; g_auto.button = CROSS; g_auto.press_until = now + 120;
        auto_log("Free Battle");
        break;
    case 2:   /* 1 Player, until character select is up */
        if (on_charsel()) { g_auto.step = 3; g_auto.t = now; g_auto.press_until = 0; auto_log("character select"); break; }
        { static const bool two = std::getenv("AUTO_2P") != nullptr; static int down_done = 0;   /* AUTO_2P=1 (test only): 2 Players */
          if (two && down_done < 1) { if (now - g_auto.t >= 1500) { auto_press(DOWN, now, 120, 600); down_done++; auto_log("2 Players"); } break; } }
        auto_press(CROSS, now, 120, 1500);
        break;
    case 3:   /* the picks are written below on every poll; Start until stage select is up */
        if (const char* fb = std::getenv("AUTO_FB")) {   /* 2 vs 2 Free Battle: all four fighters and my support */
            static int pa = -2, pb = -2;
            if (pa == -2) { pa = pb = -1; std::sscanf(fb, "%d %d", &pa, &pb); }
            if (on_charsel() && force_me >= 0) {
                vm_write32(setup_field(0, 0x08), 0); vm_write32(setup_field(0, 0x0C), (uint32_t)force_me);
                vm_write32(setup_field(2, 0x08), 0); vm_write32(setup_field(2, 0x0C), (uint32_t)force_opp);
                if (pa >= 0) { vm_write32(setup_field(1, 0x08), 0); vm_write32(setup_field(1, 0x0C), (uint32_t)pa); }
                if (pb >= 0) { vm_write32(setup_field(3, 0x08), 0); vm_write32(setup_field(3, 0x0C), (uint32_t)pb); }
                /* AUTO_FB="none none" (test only, ghost P2): a 1 vs 1 Free Battle (with the supports): the partner slots take no part */
                if (std::strncmp(fb, "none", 4) == 0) { vm_write32(setup_field(1, 0x08), 2); vm_write32(setup_field(3, 0x08), 2); }
                if (force_sup >= 0) { vm_write32(setup_field(4, 0x08), 0); vm_write32(setup_field(4, 0x0C), (uint32_t)force_sup); }
                /* Player 1 is a CPU too, so all four fight (AUTO_FB_P1=1 keeps Player 1 on the pad) */
                { const char* p1 = std::getenv("AUTO_FB_P1"); if (!(p1 && p1[0] == '1')) vm_write32(setup_field(0, 0x00), 2); }
            }
        }
        if (on_stagesel()) { g_auto.step = 4; g_auto.t = now; g_auto.press_until = 0; auto_log("stage select"); break; }
        if (now - g_auto.t >= 1500) auto_press(START, now, 120, 1500);
        break;
    case 4:   /* the port sets Unlimited time first, then the stage is written and Start goes in */
        { static unsigned long long off_since = 0;   /* gone for 0.7 s, not for one poll */
          if (!on_stagesel()) {
              if (!off_since) off_since = now;
              if (now - off_since >= 700) { off_since = 0; g_auto.step = 5; g_auto.t = now; }
              break;
          }
          off_since = 0; }
        if (std::getenv("AUTO_FB") && !std::getenv("AUTO_FB_TIME")) { vm_write32(g_seen_stage.obj + 0x78, 0); vm_write32(g_seen_stage_time.obj + 0x40, 0); }   /* no time limit (AUTO_FB_TIME=1, test only: the game's own limit) */
        if (now - g_auto.t >= 500 && (stage_time() == 0 || now - g_auto.t > 10000)) {
            /* a chosen stage: Cross opens the stage list, the value goes in, Cross confirms it (m99) */
            static int stage_phase = 0;
            static unsigned long long phase_t = 0;
            if (g_auto.stage >= 0 && stage_phase < 3) {
                if (now - phase_t < 900) break;
                phase_t = now;
                if (stage_phase == 1) {
                    std::printf("[auto] stage value was %u, now %d\n", vm_read32(g_seen_stage.obj + 0x2E4u), g_auto.stage);
                    vm_write32(g_seen_stage.obj + 0x2E4u, (uint32_t)g_auto.stage);
                } else {
                    g_auto.button = CROSS; g_auto.press_until = now + 200;
                }
                stage_phase++;
                break;
            }
            if (g_auto.stage >= 0) {
                /* Start does nothing while the stage list is open and Cross closes it, so taking
                 * turns reaches the fight from either state */
                static bool cross_next = false;
                if (now - phase_t < 900) break;
                phase_t = now;
                g_auto.button = cross_next ? CROSS : START; g_auto.press_until = now + 200;
                cross_next = !cross_next;
                break;
            }
            auto_press(START, now, 120, 1500);
        }
        break;
    case 5:   /* loading and intros: until P1 enters its first state, the moment it can move (af12) */
        if (g_auto.p1_moved) { g_auto.on = false; g_auto.press_until = 0; auto_log("fight"); break; }
        { static unsigned long long back_since = 0;   /* stage select is up again: back to that step */
          if (on_stagesel()) {
              if (!back_since) back_since = now;
              if (now - back_since >= 1500) { back_since = 0; g_auto.step = 4; g_auto.t = now; g_auto.press_until = 0; auto_log("stage select again"); break; }
          } else back_since = 0; }
        auto_press((uint16_t)(CROSS | START), now, 120, 1000);
        break;
    }
    *b = now < g_auto.press_until ? g_auto.button : 0;
    *lx = 128; *ly = 128;
}

/* Free Battle on the main menu (cursor 3) first asks "Free Battle" or
 * "Training Mode" in the port's two-button box, then lets the game go on into
 * Free Battle's own screens (1 Player / 2 Players, character select) with
 * Training on or off. Back (Esc / Circle) stays on the main menu. */
bool main_menu_open()
{
    return main_list_open();
}

/* Ports 0 and 1 (the maintainer 11-05: with Keyboard chosen in the launcher a controller is player 2, the game's own menus take
 * it, and the box ignored it, so a tester could not reach Training Mode). Button edges are kept per port; the box is
 * one, whichever port opened it, and its follow-up (release, then the Cross the game needs) runs on that port. */
void free_battle_box(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (port > 1) return;
    const uint16_t CROSS = 0x4000, CIRCLE = 0x2000, LEFT = 0x0080, RIGHT = 0x0020, START = 0x0008;
    static uint16_t prev_b[2] = { 0, 0 }, prev_dir_b[2] = { 0, 0 };
    static uint32_t owner = 0;
    static int state = 0;    /* 0 idle, 1 box open, 2 release then press Cross, 3 release */
    static int pulse = 0;
    static bool left_menu = false;
    if (g_mp_training_start) {   /* the Training Mode row of the Battle Modes page (MENU_PAGES, feat_menu_pages.cpp) */
        g_mp_training_start = false;
        if (g_training_mode) training_unlock_slots();
        g_training_mode = true; left_menu = false; for (int k = 0; k < 4; k++) g_dummy[k] = false; g_zero_star_pending = true;
        std::printf("[training] Battle Modes page: Training Mode\n"); std::fflush(stdout);
    }
    uint16_t& prev = prev_b[port];
    uint16_t& prev_dir = prev_dir_b[port];
    const uint16_t cur = *b, pressed = (uint16_t)(cur & ~prev);
    prev = cur;
    const bool on_menu = main_menu_open();
    if (g_training_mode) {   /* leaving Training: back on the main menu after its screens */
        if (!on_menu) left_menu = true;
        else if (left_menu && state == 0) {
            g_training_mode = false;
            training_unlock_slots();
            std::printf("[training] main menu: Training off\n");
        }
    }
    if (state == 1) {
        if (!cellOskDialog_overlay_active()) {
            const int r = cellOskDialog_confirm_poll();
            if (r == 1 || r == 0) {
                if (g_training_mode && r != 0) training_unlock_slots();
                g_training_mode = r == 0; left_menu = false;
                if (r == 0) { for (int k = 0; k < 4; k++) g_dummy[k] = false; g_zero_star_pending = true; }
                std::printf("[training] Free Battle box: %s\n", r == 0 ? "Training Mode" : "Free Battle");
                state = 2; pulse = 0;
            } else {
                state = 3;
            }
        } else {
            const uint16_t dir = (uint16_t)(((cur & LEFT) || *lx < 64) ? LEFT : ((cur & RIGHT) || *lx > 192) ? RIGHT : 0);
            if (dir && dir != prev_dir) cellOskDialog_overlay_key(dir == LEFT ? 0x25u : 0x27u);   /* VK_LEFT / VK_RIGHT */
            prev_dir = dir;
            if (pressed & CROSS) cellOskDialog_overlay_key(0x0Du);    /* VK_RETURN */
            if (pressed & CIRCLE) cellOskDialog_overlay_key(0x1Bu);   /* VK_ESCAPE */
        }
        *b = 0; *lx = 128; *ly = 128;
        return;
    }
    if (state == 2 || state == 3) {   /* the follow-up runs on the port that opened the box */
        if (port != owner) { *b = 0; *lx = 128; *ly = 128; return; }
    }
    if (state == 2) {   /* the game opens Free Battle on a fresh Cross press */
        if (pulse == 0 && cur != 0) { *b = 0; return; }
        pulse++;
        *b = (uint16_t)((pulse >= 2 && pulse <= 5) ? CROSS : 0);
        if (pulse > 6) state = 0;
        return;
    }
    if (state == 3) {
        if (cur == 0) state = 0;
        else { *b = 0; return; }
    }
    if ((pressed & (CROSS | START)) && !on_menu && in_menu_scene() && vm_read32(0x00956550u) == 3 &&
        vm_read32(0x0095654Cu) == 0)
        std::printf("[training] box not offered: step %u CCB0 %08X main %08X seen %llu ms ago\n", vm_read32(0x0094DEC4u),
                    vm_read32(0x0096CCB0u), (uint32_t)g_seen_main.obj, GetTickCount64() - g_seen_main.ms);
    if (!g_auto.on && !mp_on() && (pressed & (CROSS | START)) && on_menu && vm_read32(0x00956550u) == 3 &&
        cellOskDialog_choice_open(mpw(3, jml::MENU_CHOOSE_MODE, mpl(jml::MENU_CHOOSE_MODE, jml::MENU_FREE_BATTLE, jml::MENU_TRAINING_MODE)),
                                  mpw(4, jml::MENU_FREE_BATTLE, mpl(jml::MENU_CHOOSE_MODE, jml::MENU_FREE_BATTLE, jml::MENU_TRAINING_MODE)), mpw(5, jml::MENU_TRAINING_MODE, mpl(jml::MENU_CHOOSE_MODE, jml::MENU_FREE_BATTLE, jml::MENU_TRAINING_MODE)))) {
        state = 1; owner = port; prev_dir_b[0] = prev_dir_b[1] = 0;
        *b = (uint16_t)(cur & ~(CROSS | START));
    }
}

bool g_exit_filter_on = false;
bool g_free_battle_box = true;

/* PROBE_FADE=1 (test only): raw dumps to probe_fade.bin for finding the stage select fade and the combo number.
 * Records: kind (1 stage select screen, 2 time box, 3 battle HUD part), ms, object, vtable, buttons, then words. */
uint32_t g_pf_hud[128]; int g_pf_nhud = 0;
void pf_note_hud(uint32_t o)
{
    if (!kExp) return;   /* experiment */
    for (int i = 0; i < g_pf_nhud; i++) if (g_pf_hud[i] == o) return;
    if (g_pf_nhud < 128) g_pf_hud[g_pf_nhud++] = o;
}
void pf_rec(FILE* f, uint32_t kind, uint32_t obj, uint32_t b, uint32_t words)
{
    const uint32_t hdr[6] = { kind, (uint32_t)GetTickCount64(), obj, vm_read32(obj), b, words };
    std::fwrite(hdr, 4, 6, f);
    for (uint32_t k = 0; k < words; k++) { const uint32_t v = vm_read32(obj + k * 4); std::fwrite(&v, 4, 1, f); }
}
void fade_probe_tick(uint16_t b)
{
    if (!kExp) return;   /* experiment */
    static FILE* f = nullptr;
    if (!f) f = std::fopen("probe_fade.bin", "wb");
    if (!f) return;
    static unsigned long long stage_seen = 0, hud_last = 0;
    static uint32_t st = 0, box = 0;
    const unsigned long long now = GetTickCount64();
    if (on_stagesel()) { stage_seen = now; st = g_seen_stage.obj; box = g_seen_stage_time.obj; }
    if (st && now - stage_seen < 4000) { pf_rec(f, 1, st, b, 0x100); pf_rec(f, 2, box, b, 0x40); }
    if (training_fight_scene() && now - hud_last >= (exp_env("PROBE_VG2") ? 100u : 50u)) {
        hud_last = now;
        if (!exp_env("PROBE_VG2")) for (int i = 0; i < g_pf_nhud; i++) pf_rec(f, 3, g_pf_hud[i], b, 0x100);
        if (exp_env("PROBE_VG2")) { if (g_vg_arc) pf_rec(f, 5, g_vg_arc, b, 0x100); pf_rec(f, 4, 0x4902A000u, b, 0x400); }
    }
    if (!training_fight_scene() && !(st && now - stage_seen < 4000)) g_pf_nhud = 0;
    std::fflush(f);
}


/* PROBE_VG=1 (test only): the middle arc's value (HUD part 0x0087A1E0, +0x2C) follows the Victory Gauge. Each
 * time it changes, guest memory is searched for the same number (as a 32-bit integer, as a float, and as a
 * float of value / 1000), keeping the addresses that held the new value every time. */
uint32_t g_vg_arc = 0;
void vg_probe_tick()
{
    if (!kExp) return;   /* experiment */
    static std::vector<uint32_t> cand[3];
    static bool first[3] = { true, true, true };
    static uint32_t last = 0;
    if (!g_vg_arc || vm_read32(g_vg_arc) != 0x0087A1E0u || !training_fight_scene()) return;
    /* VG_SET=<n> (test only): once one address besides the arc is left, write n there on every pad read,
     * and dump 0x800 bytes around it once (vg_dump.bin, from address - 0x400). */
    static const int vg_set = exp_env("VG_SET") ? std::atoi(exp_env("VG_SET")) : -1;
    if (vg_set >= 0 && cand[0].size() == 2) {
        const uint32_t ea = cand[0][0] == g_vg_arc + 0x2C ? cand[0][1] : cand[0][0];
        static bool dumped = false;
        if (!dumped) {
            dumped = true;
            if (FILE* f = std::fopen("vg_dump.bin", "wb")) { std::fwrite(&ea, 4, 1, f); std::fwrite(vm_base + ea - 0x400, 1, 0x800, f); std::fclose(f); }
            std::printf("[vg] holding 0x%08X at %d\n", ea, vg_set); std::fflush(stdout);
        }
        static int writes = 0;
        static const bool once = exp_env("VG_ONCE") != nullptr;
        if (!once || writes++ == 0) vm_write32(ea, (uint32_t)vg_set);
        static unsigned long long lastlog = 0;
        const unsigned long long now = GetTickCount64();
        if (now - lastlog >= 200) {
            lastlog = now;
            std::printf("[vg] t %llu value %d words", now, (int32_t)vm_read32(ea));
            for (int k = -8; k < 8; k++) std::printf(" %08X", vm_read32(ea + k * 4));
            std::printf("\n");
        }
    }
    const uint32_t v = vm_read32(g_vg_arc + 0x2C);
    if (v == last || v == 0) return;
    last = v;
    union { float f; uint32_t u; } a, b; a.f = (float)v; b.f = (float)v / 1000.0f;
    const uint32_t want[3] = { v, a.u, b.u };
    auto big = [](const uint8_t* q) { return ((uint32_t)q[0] << 24) | ((uint32_t)q[1] << 16) | ((uint32_t)q[2] << 8) | q[3]; };
    static const uint32_t ranges[][2] = { { 0x00800000u, 0x00A00000u }, { 0x10000000u, 0x10100000u }, { 0x40000000u, 0x4CA30000u } };
    for (int k = 0; k < 3; k++) {
        std::vector<uint32_t> keep;
        if (first[k]) {
            for (const auto& r : ranges)
                for (uint32_t ea = r[0]; ea < r[1]; ea += 4) if (big(vm_base + ea) == want[k]) keep.push_back(ea);
            first[k] = false;
        } else {
            for (uint32_t ea : cand[k]) if (big(vm_base + ea) == want[k]) keep.push_back(ea);
        }
        cand[k].swap(keep);
        std::printf("[vg] arc %u: %s %zu left:", v, k == 0 ? "int" : k == 1 ? "float" : "float/1000", cand[k].size());
        for (size_t i = 0; i < cand[k].size() && i < 12; i++) std::printf(" %08X", cand[k][i]);
        std::printf("\n");
    }
    std::fflush(stdout);
}

/* Only the input chosen in the launcher plays (the maintainer 11-05): the other device (the keyboard with Controller chosen, a
 * controller with Keyboard chosen) is player 2, and player 2 only counts after Free Battle > 2 Players, until the main
 * menu shows again. Before, it drove the menus and fights of a 1-player game too. PAD_P2_ALWAYS=1: the old way. */
bool g_two_players = false;
void two_player_watch(uint16_t b)   /* port 0, every poll */
{
    static uint16_t prev = 0;
    const uint16_t pressed = (uint16_t)(b & ~prev);
    prev = b;
    if (main_menu_open()) { g_two_players = false; return; }
    /* Free Battle's 1 Player / 2 Players list (tb_list_rows): widget at +0x90, cursor +4 counted from the bottom */
    if (!(pressed & (0x4000 | 0x0008)) || vm_read32(0x0095654Cu) != 2 || !screen_up(g_seen_main, 0x0087D600u)) return;
    const bool two = vm_read32(g_seen_main.obj + 0x90 + 4) == 0;
    if (two != g_two_players) { std::printf("[pad] %s\n", two ? "2 Players: player 2's pad counts" : "1 Player: player 2's pad off"); std::fflush(stdout); }
    g_two_players = two;
}

/* SHADOW_RANGE=<f> ("Shadow distance" in the launcher: 1 Normal, 2 Far; 1-2): the game keeps shadows within a range
 * of its ShadowServer (the singleton func_003CD9E4 returns, *(*(r2 + 0x464C))): +0xF0 = 0.5 near, +0xF4 = far (150 in
 * a fight, 10 in the intros). Far scales the far end each poll, so shadows reach further from the fighter. More than
 * x2 spreads the shadow map's depth too thin: speckled self-shadow patches and a line that moves with the camera,
 * and from about x8 other fighters' shadows drop out (the maintainer's test, 11-10). docs/archive/jstars-notes/GRAPHICS_MAP.md. */
void shadow_range_tick()
{
    static float f = 1.0f;
    static int sgen = -1;
    const int generation = jsp_setting_gen();
    if (sgen != generation) {   /* live: local page or temporary session layer */
        const auto inputs = jpss::reader_snapshot();
        const float v = session_setting_float(inputs.live[(size_t)jpss::Key::ShadowRange], 1.0f);
        f = v < 1.0f ? 1.0f : v > 2.0f ? 2.0f : v;
        sgen = generation;
    }
    static float base = 0.0f, written = -1.0f;
    static uint32_t range_server = 0;
    if (f <= 1.0f && written < 0.0f) return;
    const uint32_t srv = vm_read32(vm_read32(0x008D3888u + 0x464Cu));
    if (srv < 0x10000u || srv >= 0xF0000000u) return;
    // A different server owns a different original range, even when its
    // current value happens to equal what was written to the previous one.
    if (srv != range_server) {
        range_server = srv;
        base = 0.0f;
        written = -1.0f;
    }
    if (f <= 1.0f) {   /* back to Normal: put the game's own value back once */
        const uint32_t raw0 = vm_read32(srv + 0xF4); float cur0; std::memcpy(&cur0, &raw0, 4);
        if (cur0 == written && base > 0.0f) { uint32_t w; std::memcpy(&w, &base, 4); vm_write32(srv + 0xF4, w); }
        written = -1.0f;
        return;
    }
    const uint32_t raw = vm_read32(srv + 0xF4); float cur; std::memcpy(&cur, &raw, 4);
    if (cur != written) base = cur;   /* the game set a new value */
    if (!(base > 0.0f && base < 100000.0f)) return;
    const float want = base * f;
    if (want != cur) { uint32_t w; std::memcpy(&w, &want, 4); vm_write32(srv + 0xF4, w); }
    written = want;
}

/* the texture patch hook: the Exit Game label (EXIT_OPTION) and the two-page menu's row pictures (feat_menu_pages.cpp) */
static void tex_patch_all(uint32_t off, uint32_t w, uint32_t h, uint32_t fmt)
{
    if (g_exit_filter_on) exit_label_patch(off, w, h, fmt);
    mp_tex_upload(off, w, h, fmt);
}

void game_pad_filter(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    if (port == 0) { shadow_range_tick(); fps_counter_apply(); }
    if (port == 0 && g_ghost_rec_on && on_stagesel()) { g_ghost_stage = (int)vm_read32(g_seen_stage.obj + 0x6C); g_ghost_time = (int)vm_read32(g_seen_stage.obj + 0x78); }   /* the ghost recorder's header (read only) */
    if (port == 0 && on_stagesel()) g_presence_stage = presence_stage();   /* ENHANCEMENT (Discord presence): the stage chosen when the screen closes (read only; FIX: +0x6C, not the focused box) */
    if (!(jsp_ps_active && jsp_ps_active())) {   /* the feature files (not while the Port Settings screen is up) */
        if (train_menu_pad && train_menu_pad(port, b, lx, ly)) return;   /* the Training pause menu is up (feat_training_menu.cpp) */
        if (arc_coop_pad) arc_coop_pad(port, b, lx, ly);   /* feat_arcade_coop.cpp */
        if (train_opt_pad) train_opt_pad(port, b, lx, ly);   /* feat_training_opts.cpp */
    }
    /* after the Arcade file: on the partner's box of Arcade for 2 Players that file adds Player 2's pad to Player 1's, and the
     * viewer's list must see (and keep from the hidden grid) those presses too */
    if (model_preview_pad) model_preview_pad(port, b, lx, ly);   /* feat_model_preview.cpp */
    if (port == 1 && g_tb_running && !pause_up()) { *b = g_tb_buttons[1]; *lx = g_tb_lx[1]; *ly = g_tb_ly[1]; }
    else if (port == 1 && !g_two_players) {
        static const bool always = [] { const char* e = std::getenv("PAD_P2_ALWAYS"); return e && *e == '1'; }();
        if (!always) { *b = 0; *lx = 128; *ly = 128; return; }
    }
    if (port == 0) two_player_watch(*b);
    if (port == 0) psbar_tick();   /* feat_menu_pages.cpp: the Port Settings hints on the game's button bar */
    if (six_pad_lock) six_pad_lock(port, b, lx, ly);   /* feat_3v3.cpp: the 3v3 Character Select lock */
    if (jsp_ps_pad && jsp_ps_pad(port, b, lx, ly)) return;   /* the Port Settings screen is up (feat_port_settings.cpp) */
    if (port == 0) {
        /* MODEL_BODY=<3 digits>: test only, for fighters with empty models (Jotaro 019). The game names model
         * packs "character/model/character_model_%03d_x.pak"; putting the digits in the three strings makes
         * every fighter and support in the fight load that one body. */
        static bool body_done = false;
        if (!body_done) {
            body_done = true;
            const char* e = exp_env("MODEL_BODY");
            if (e && std::strlen(e) == 3) {
                /* "%03d_x.pak" starts at +0x20 of each string; it becomes "NNN_x.pak". */
                static const struct { uint32_t ea; char kind; } k_body[] = { { 0x007D2B98u, 'm' }, { 0x007D2BC8u, 'v' }, { 0x007D2BF8u, 'i' } };
                for (const auto& t : k_body) {
                    const uint32_t at = t.ea + 0x20u;
                    if (vm_read32(at) != 0x25303364u) continue;   /* "%03d" */
                    vm_write32(at, ((uint32_t)(uint8_t)e[0] << 24) | ((uint32_t)(uint8_t)e[1] << 16) | ((uint32_t)(uint8_t)e[2] << 8) | 0x5Fu);   /* "NNN_" */
                    vm_write32(at + 4, ((uint32_t)(uint8_t)t.kind << 24) | 0x002E7061u);   /* "x.pa" */
                    vm_write32(at + 8, 0x6B000000u);   /* "k" */
                }
                std::printf("[body] model packs forced to %s\n", e);
            }
            /* FIGHTER_PACK=<3 digits>: test only. Every fighter loads this fighter's battle_character pack
             * (motions, attack table), keeping its own model, text and sound. "%03d_x.pak" is at +0x2C. */
            const char* fp = exp_env("FIGHTER_PACK");
            if (fp && std::strlen(fp) == 3) {
                static const struct { uint32_t ea; char kind; } k_pack[] = { { 0x007D22C8u, 'm' }, { 0x007D2300u, 'v' }, { 0x007D2338u, 'i' } };
                for (const auto& t : k_pack) {
                    const uint32_t at = t.ea + 0x2Cu;
                    if (vm_read32(at) != 0x25303364u) continue;   /* "%03d" */
                    vm_write32(at, ((uint32_t)(uint8_t)fp[0] << 24) | ((uint32_t)(uint8_t)fp[1] << 16) | ((uint32_t)(uint8_t)fp[2] << 8) | 0x5Fu);
                    vm_write32(at + 4, ((uint32_t)(uint8_t)t.kind << 24) | 0x002E7061u);
                    vm_write32(at + 8, 0x6B000000u);
                }
                std::printf("[pack] fighter packs forced to %s\n", fp);
            }
        }
        /* TGS_CHARSEL: test only. The game names its character select packs in four strings;
         * point them at the unused progress/character_select_tgs/ packs. The 72-byte slots have room. */
        static bool tgs_done = false;
        if (!tgs_done) {
            tgs_done = true;
            if (exp_env("TGS_CHARSEL")) {
                static const struct { uint32_t ea; const char* name; } k_tgs[] = {
                    { 0x007D4F18u, "progress/character_select_tgs/progress_scene_character_select_ALL_m.pak" },
                    { 0x007D4F60u, "progress/character_select_tgs/progress_scene_character_select_ALL_v.pak" },
                    { 0x007D4FA8u, "progress/character_select_tgs/progress_scene_character_select_%s_m.pak" },
                    { 0x007D4FF0u, "progress/character_select_tgs/progress_scene_character_select_%s_v.pak" },
                };
                /* TGS_CHARSEL is a mask of which packs to swap: 1 ALL_m, 2 ALL_v, 4 %s_m, 8 %s_v. */
                const int tgs_mask = std::atoi(exp_env("TGS_CHARSEL"));
                int tgs_bit = 1;
                for (const auto& t : k_tgs) {
                    const bool tgs_on = (tgs_mask & tgs_bit) != 0;
                    tgs_bit <<= 1;
                    if (!tgs_on) continue;
                    char buf[72] = {0};
                    std::strncpy(buf, t.name, sizeof buf - 1);
                    for (uint32_t o = 0; o < sizeof buf; o += 4) {
                        const uint8_t* q = (const uint8_t*)buf + o;
                        vm_write32(t.ea + o, ((uint32_t)q[0] << 24) | ((uint32_t)q[1] << 16) | ((uint32_t)q[2] << 8) | q[3]);
                    }
                }
                std::printf("[tgs] character select packs pointed at character_select_tgs\n");
            }
        }
        /* SIX_PROBE=1 (test only, the maintainer 11-05: can a match hold 6 fighters?): the battle setup table (0x009540E4,
         * 0x2C a slot) dumped, 12 slots, whenever the character select is left or a fight starts. FORCE_SLOTS=
         * "slot:id[:ctl[:stars]],..." writes those slots while the character select is up (+0x08 = 1 takes part,
         * +0x0C the character, +0x00 the controller, +0x18 the stars). */
        { static const bool sp = exp_env("SIX_PROBE") != nullptr;
          static bool was_cs = false, was_fight = false;
          const bool cs = on_charsel(), fight = training_fight_scene() || vm_read32(0x0094DEC4u) == 0x14;
          if (sp && ((was_cs && !cs) || (fight && !was_fight))) {
              std::printf("[six] setup at %s:\n", fight && !was_fight ? "fight start" : "leaving character select");
              for (int k = 0; k < 12; k++) {
                  std::printf("[six]  slot %2d:", k);
                  for (uint32_t o = 0; o < 0x2C; o += 4) std::printf(" %08X", vm_read32(setup_field(k, o)));
                  std::printf("\n");
              }
              std::fflush(stdout);
              /* The battle world (func_00030A14: *(TOC-0x7A90)): per team a list of unit indices at +0x34 + team*0x18
               * (-1 = none; func_00031968 walks 4 of them), and unit records of 0x94 bytes at +0x60 + index*0x94. */
              { const uint32_t w = vm_read32(vm_read32(0x008D3888u - 0x7A90u));
                std::printf("[six] battle world %08X\n", w);
                if (w > 0x10000u && w < 0xF0000000u) {
                    for (int t = 0; t < 2; t++) {
                        std::printf("[six]  team %d units:", t);
                        for (int k = 0; k < 6; k++) std::printf(" %d", (int)(int32_t)vm_read32(w + 0x34 + t * 0x18 + k * 4));
                        std::printf("\n");
                    }
                    for (int u = 0; u < 8; u++) {
                        std::printf("[six]  unit %d:", u);
                        for (uint32_t o = 0; o < 0x40; o += 4) std::printf(" %08X", vm_read32(w + 0x60 + u * 0x94 + o));
                        std::printf("\n");
                    }
                }
                std::fflush(stdout); }
              /* Where else are the team's characters? The VS screen has three boxes a team (the maintainer's screenshot): look
               * for P1's character followed by the partner's at a fixed step, in the game's data and its heap, and
               * show the word one more step on (a third member's place?). */
              const uint32_t c0 = vm_read32(setup_field(0, 0x0C)), c1 = vm_read32(setup_field(1, 0x0C));
              const uint32_t c2 = vm_read32(setup_field(2, 0x0C)), c3 = vm_read32(setup_field(3, 0x0C));
              static const uint32_t ranges[][2] = { { 0x00800000u, 0x00A00000u }, { 0x10000000u, 0x10200000u }, { 0x40000000u, 0x4CA30000u } };
              int found = 0;
              /* the battle's own copy: all four fighters in slot order at one step, then what follows (Supports?) */
              if (fight && !was_fight) {
                  int nb = 0;
                  for (const auto& rg : ranges)
                      for (uint32_t ea = rg[0]; ea < rg[1] && nb < 30; ea += 4) {
                          if (vm_read32(ea) != c0) continue;
                          for (uint32_t st = 4; st <= 0x1000 && nb < 30; st += 4)
                              if (vm_read32(ea + st) == c1 && vm_read32(ea + 2 * st) == c2 && vm_read32(ea + 3 * st) == c3) {
                                  nb++;
                                  std::printf("[six] copy? %08X step %u: then %08X %08X | words before: %08X %08X %08X\n", ea, st,
                                              vm_read32(ea + 4 * st), vm_read32(ea + 5 * st), vm_read32(ea - 4), vm_read32(ea - 8), vm_read32(ea - 12));
                              }
                      }
                  std::fflush(stdout);
              }
              for (const auto& rg : ranges)
                  for (uint32_t ea = rg[0]; ea < rg[1] && found < 40; ea += 4) {
                      if (vm_read32(ea) != c0) continue;
                      for (uint32_t st = 4; st <= 0x200; st += 4) {
                          if (vm_read32(ea + st) != c1) continue;
                          /* the other team should sit nearby with the same step */
                          bool other = false; uint32_t ost = 0;
                          for (uint32_t o = 4; o <= 0x800 && !other; o += 4)
                              if (vm_read32(ea + o) == c2 && vm_read32(ea + o + st) == c3) { other = true; ost = o; }
                          if (!other) continue;   /* both teams with the same step: a team list, not chance */
                          std::printf("[six] %08X: %u then %u %+d later, next %08X | team 2 at %+d: %u %u, its next %08X\n", ea, c0, c1,
                                      (int)st, vm_read32(ea + 2 * st), (int)ost, c2, c3, vm_read32(ea + ost + 2 * st));
                          if (++found >= 40) break;
                      }
                  }
              std::fflush(stdout);
          }
          /* SIX_POKE="addr[,addr...]" (test only): from leaving the character select until the fight, write character
           * 34 at those addresses every poll, to see whether one of them is the VS screen's 3rd box. */
          { static bool between = false;
            if (was_cs && !cs) between = true;
            if (fight) between = false;
            g_six_loading = between;
            if (between) if (const char* e = exp_env("SIX_POKE")) {
                const char* q = e;
                while (*q) { char* end; const uint32_t a = (uint32_t)std::strtoul(q, &end, 16); if (end == q) break;
                             if (a) vm_write32(a, 34u); q = (*end == ',') ? end + 1 : end; if (*end != ',') break; }
            } }
          /* Which TOC entries point at or near the setup table, so the game code that reads it can be found in the
           * recompiled sources by its r2 offset. Once. */
          { static bool toc_done = false;
            if (sp && !toc_done) { toc_done = true;
                const uint32_t toc = 0x008D3888u;
                for (int32_t off = -0x8000; off < 0x8000; off += 4) {
                    const uint32_t v = vm_read32(toc + (uint32_t)off);
                    if (v >= 0x00953F00u && v < 0x00954300u)
                        std::printf("[six] TOC %+d (r2 %s0x%X) = %08X (setup %+d)\n", off, off < 0 ? "-" : "+", off < 0 ? -off : off,
                                    v, (int)(v - 0x009540E4u));
                }
                std::fflush(stdout); } }
          six_watch_tick(cs);
          /* SIX_LOADDUMP=1 (test only): the 6 battle-world unit records in full, every 3 s while the match loads,
           * to compare a normal load with a stuck 3v3 one */
          { static const bool ld = exp_env("SIX_LOADDUMP") != nullptr; static unsigned long long last = 0;
            const unsigned long long now = GetTickCount64();
            if (ld && g_six_loading && now - last > 3000) { last = now;
                const uint32_t w = vm_read32(vm_read32(0x008D3888u - 0x7A90u));
                if (w > 0x10000u && w < 0xF0000000u) {
                    std::printf("[sixload] t=%llu world %08X head", now, w);
                    for (uint32_t o = 0; o < 0x60; o += 4) std::printf(" %08X", vm_read32(w + o));
                    std::printf("\n");
                    for (int u = 0; u < 6; u++) {
                        std::printf("[sixload]  unit %d:", u);
                        for (uint32_t o = 0; o < 0x94; o += 4) std::printf(" %08X", vm_read32(w + 0x60 + (uint32_t)u * 0x94u + o));
                        std::printf("\n");
                    }
                    std::fflush(stdout);
                } } }
          /* SIX_3V3=1 (test only): while the match loads, every battle-world unit marked as a Support (+0x08 = 3) is
           * marked as a partner (2), so the battle builder (func_000ED344) makes it a fighter: 3 against 3. */
          { static const bool on3 = exp_env("SIX_3V3") && exp_env("SIX_3V3")[0] == '1';   /* mode 2: the role watch in six_veh */
            if (on3 && g_six_loading) {
                const uint32_t w = vm_read32(vm_read32(0x008D3888u - 0x7A90u));
                if (w > 0x10000u && w < 0xF0000000u)
                    for (int u = 0; u < 6; u++) {
                        const uint32_t rec = w + 0x60 + (uint32_t)u * 0x94u;
                        if (vm_read32(rec + 8) == 3u) {
                            vm_write32(rec + 8, 2u);
                            static int n = 0;
                            if (n++ < 12) { std::printf("[six] unit %d: Support -> partner (char %u, team %u)\n", u, vm_read32(rec) >> 16, vm_read32(rec + 0xC)); std::fflush(stdout); }
                        }
                    }
            } }
          was_cs = cs; was_fight = fight;
          if (cs) if (const char* e = exp_env("FORCE_SLOTS")) {
              const char* q = e;
              while (*q) {
                  int s = -1, id = -1, ctl = -1, st = -1, used = 0;
                  if (std::sscanf(q, "%d:%d%n", &s, &id, &used) < 2) break;
                  q += used;
                  if (*q == ':') { int u2 = 0; if (std::sscanf(q, ":%d%n", &ctl, &u2) == 1) q += u2; }
                  if (*q == ':') { int u3 = 0; if (std::sscanf(q, ":%d%n", &st, &u3) == 1) q += u3; }
                  int team = -1;
                  if (*q == ':') { int u4 = 0; if (std::sscanf(q, ":%d%n", &team, &u4) == 1) q += u4; }
                  if (s >= 0 && s < 12) {
                      vm_write32(setup_field(s, 0x08), 1); vm_write32(setup_field(s, 0x0C), (uint32_t)id);   /* +0x08: 1 takes part, 2 not (six1 dump) */
                      if (ctl >= 0) vm_write32(setup_field(s, 0x00), (uint32_t)ctl);
                      if (st >= 0) vm_write32(setup_field(s, 0x18), (uint32_t)st);
                      if (team >= 0) vm_write32(setup_field(s, 0x10), (uint32_t)team);   /* +0x10: the team, 0 or 1 */
                  }
                  if (*q == ',') q++; else break;
              }
          } }
        ko_stagesel(b);   /* before the auto-pilot, which drives the pad on Stage Select */
        if (six_pad_watch && port == 0) six_pad_watch(port, b);   /* feat_3v3.cpp: battle setup, roles while loading */
        auto_fight(b, lx, ly);
        mp_pad(port, b);   /* feat_menu_pages.cpp: the two-page main menu (on by default) */
        if (six_ask_pad) six_ask_pad(port, b, lx, ly);   /* feat_3v3.cpp: the 2 vs 2 / 3 vs 3 window */
        if (g_free_battle_box) free_battle_box(port, b, lx, ly);
        tb_list_rows(*b);
        if (training_active()) {
            training_tick();
            bal_tick(*b, *lx, *ly);
            g_dummy_live = training_practice_rules() ? training_dummy_mask() : 0;   /* GT0: never a dummy in a ghost match */
            static int dbg = -1;
            if (dbg < 0) { const char* e = std::getenv("TRAINING_DEBUG"); dbg = e && e[0] == '1'; }
            static unsigned long long last = 0;
            if (dbg && GetTickCount64() - last > 3000) {
                last = GetTickCount64();
                std::printf("[training] dbg: scene %X fighters %d mask %X dummies %d recs %u/%u %u/%u %u/%u %u/%u\n",
                            vm_read32(0x0094DEC4u), g_train_count, g_dummy_live, g_ndummy,
                            vm_read32(setup_field(0, 0x08)), vm_read32(setup_field(0, 0x18)),
                            vm_read32(setup_field(1, 0x08)), vm_read32(setup_field(1, 0x18)),
                            vm_read32(setup_field(2, 0x08)), vm_read32(setup_field(2, 0x18)),
                            vm_read32(setup_field(3, 0x08)), vm_read32(setup_field(3, 0x18)));
                std::fflush(stdout);
            }
            training_lock_slots();
            if (on_charsel()) training_charsel(b, lx);
            if (g_training_mode) stage_lock(b, lx);
            tb_stage(b, lx, ly);
            if (on_charsel()) {
                /* TRAINING_FORCE: a file holding "<me> <opponent> <support>", read while on this screen, so one run can walk the cast */
                static int force_poll = 0;
                if (force_poll++ % 30 == 0) {
                    if (const char* e = exp_env("TRAINING_FORCE")) {
                        if (FILE* ff = std::fopen(e, "r")) {
                            if (std::fscanf(ff, "%d %d %d", &force_me, &force_opp, &force_sup) != 3) force_me = -1;
                            std::fclose(ff);
                        }
                    }
                }
            }
            if (force_me >= 0 && on_charsel()) {    /* scripted sessions: who fights, opponent at 0 stars (the game reads the picks when leaving this screen) */
                vm_write32(setup_field(0, 0x08), 0); vm_write32(setup_field(0, 0x0C), (uint32_t)force_me);
                vm_write32(setup_field(2, 0x08), 0); vm_write32(setup_field(2, 0x0C), (uint32_t)force_opp);
                { static const int stars = exp_env("TRAINING_FORCE_STARS") ? std::atoi(exp_env("TRAINING_FORCE_STARS")) : 0;   /* test only */
                  vm_write32(setup_field(2, 0x18), (uint32_t)stars); g_dummy[2] = stars == 0; }
                if (force_sup >= 0) { vm_write32(setup_field(4, 0x08), 0); vm_write32(setup_field(4, 0x0C), (uint32_t)force_sup); }
            }
        }
        if (jsp_gt_tick) jsp_gt_tick();   /* GT0: the ghost match's rules and requests (feat_ghost_training.cpp; nothing without a ghost) */
        if (jsp_gt_pad) jsp_gt_pad(port, b);
        imp_mode_tick(port, b, lx, ly);
        impossible_charsel(b, lx);
        if (training_active()) {
            pause_tick(b); settings_tick(); tb_tick(b, lx, ly);
            if (!g_tb_running) freecam_tick(b, lx, ly);
            if (!g_tb_running && !g_set_freecam) groupcam_tick();
        }
        readout_tick();   /* the Training readout: drawn in a Training fight, closed everywhere else */
        { static const bool pf = exp_env("PROBE_FADE") != nullptr; if (pf) fade_probe_tick(*b); }
        { static const bool pv = exp_env("PROBE_VG") != nullptr; if (pv) vg_probe_tick(); }
        if (g_probe_on != 2 && exp_env("TRAINING_PROBE")) probe_tick();
        probe_flag_tick();
    }
    if (port == 0 && g_ghost_rec_on && jsp_ghost_rec_pad) jsp_ghost_rec_pad(b, lx, ly, g_cam_rx, g_cam_ry);   /* the ghost recorder: one row per frame (offline fights) */
    if (port == 1 && g_free_battle_box) free_battle_box(port, b, lx, ly);   /* player 2's pad (see free_battle_box) */
    if (g_exit_filter_on) exit_option_filter(port, b, lx, ly);
}

}  // namespace

/* for feat_menu_pages.cpp */
extern "C" uint32_t jsp_main_menu_obj(void) { return (uint32_t)g_seen_main.obj; }
extern "C" int jsp_main_list_open(void) { return main_list_open() ? 1 : 0; }
extern "C" int jsp_in_menu_scene(void) { return in_menu_scene() ? 1 : 0; }
/* for jsp_port_menu.cpp (the automatic resolution's safe mode): fight_hud_up() lives in this file's namespace */
extern "C" int jsp_fight_hud_up(void) { return fight_hud_up() ? 1 : 0; }
/* for feat_3v3.cpp */
extern "C" SeenScreen* jsp_seen_charsel(void) { return &g_seen_charsel; }
extern "C" SeenScreen* jsp_seen_main_screen(void) { return &g_seen_main; }
extern "C" int jsp_on_charsel(void) { return on_charsel() ? 1 : 0; }
extern "C" int jsp_on_stagesel(void) { return on_stagesel() ? 1 : 0; }
extern "C" int jsp_training_active(void) { return training_active() ? 1 : 0; }
extern "C" int jsp_training_fight_scene(void) { return training_fight_scene() ? 1 : 0; }
/* ENHANCEMENT (Discord Rich Presence, jsp_discord.cpp): the screen, the picks and the fight's units, read only, from any thread (racy
 * plain reads of flags and guest words; a stale value shows for one 2 s update at most). */
static bool presence_readable(uint32_t ea, uint32_t n)   /* [ea, ea+n) is committed, readable guest memory */
{
    if (!vm_base) return false;
    for (uint64_t a = ea, end = (uint64_t)ea + n; a < end; ) {
        MEMORY_BASIC_INFORMATION mi;
        if (!VirtualQuery(vm_base + a, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
        const uint64_t next = (uint64_t)((uint8_t*)mi.BaseAddress - vm_base) + mi.RegionSize;
        if (next <= a) return false;
        a = next;
    }
    return true;
}
extern "C" void jsp_game_presence(JspPresenceRaw* r)
{
    *r = JspPresenceRaw{};
    const bool hud = fight_hud_up();
    r->fight = hud ? 1 : 0;
    r->menu = !hud && in_menu_scene() ? 1 : 0;
    r->title = !hud && vm_read32(0x0094DEC4u) == 3u && !main_list_open() ? 1 : 0;
    r->charsel = on_charsel() ? 1 : 0;
    r->stagesel = on_stagesel() ? 1 : 0;
    r->training = g_training_mode ? 1 : 0;
    r->stage_focus = g_presence_stage;
    for (int k = 0; k < 6; k++) {
        r->kind[k] = (int)vm_read32(setup_field(k, 0x00));
        r->part[k] = (int)vm_read32(setup_field(k, 0x08));
        r->chr[k] = (int)vm_read32(setup_field(k, 0x0C));
    }
    { const uint32_t row = vm_read32(0x00956550u); r->menu_row = row <= 8u ? (int)row : -1; }
    if (!hud) return;
    /* FIX (Discord presence, wrong names): who fights comes from the battle world's units, not the setup records above. Those are
     * the menus' picks: the native online fight never writes them (all zero, which reads as Luffy four times), and their team is the
     * record's +0x10, not its slot. The units are what the battle was built from, in every mode. Heap words, so each range is checked
     * as committed first; an id without a name is dropped later (jsp_discord_state.h). */
    const uint32_t w0 = vm_read32(0x008D3888u - 0x7A90u);
    const uint32_t world = (w0 >= 0x00010000u && w0 < 0x01000000u && !(w0 & 3u)) ? vm_read32(w0) : 0u;
    if (world >= 0x10000000u && world < 0x60000000u && !(world & 3u) && presence_readable(world, 0x60u + 6u * 0x94u)) {
        int n = 0;
        bool seen[6] = {};
        for (uint32_t t = 0; t < 2; t++)
            for (uint32_t k = 0; k < 4 && n < 6; k++) {
                const int32_t u = (int32_t)vm_read32(world + 0x34u + t * 0x18u + k * 4u);
                if (u < 0 || u > 5 || seen[u]) continue;
                const uint32_t rec = world + 0x60u + 0x94u * (uint32_t)u;
                const uint32_t team = vm_read32(rec + 0x0Cu), role = vm_read32(rec + 0x08u);
                if (team != t || role < 1u || role > 3u) continue;   /* the list and the unit disagree: not trusted */
                seen[u] = true;
                r->u_chr[n] = (int)(vm_read32(rec) >> 16);
                r->u_team[n] = (int)team;
                r->u_role[n] = (int)role;
                r->u_cpu[n] = vm_read32(rec + 0x20u) == 3u ? 1 : 0;
                n++;
            }
        r->units = n;
    }
    /* the KO score, when the KO counters were found (KO tracking: online rollback, a KO count other than 3, KO_LOG) */
    int ko[2] = { -1, -1 };
    for (int s = 0; s < 2; s++) {
        const uint32_t a = g_ko_counter[s];
        if (a < 0x10000000u || a >= 0x20000000u || (a & 3u) || !presence_readable(a, 0x2Cu) || vm_read32(a) != 0x00876558u) break;
        const int32_t cnt = (int32_t)vm_read32(a + 0x24u), lim = (int32_t)vm_read32(a + 0x28u);
        if (cnt < 0 || cnt > 20 || lim < 1 || lim > 20 || cnt > lim) break;
        ko[s] = cnt;
    }
    if (ko[0] >= 0 && ko[1] >= 0) { r->ko[0] = ko[0]; r->ko[1] = ko[1]; }
}
/* for feat_model_preview.cpp: 0 Free Battle, 1 Impossible 2 vs 1 (the Impossible modes come through Free Battle's screens) */
extern "C" int jsp_imp_mode(void) { return g_imp_mode; }
/* for feat_arcade_coop.cpp */
extern "C" int jsp_ac_main_menu_open(void) { return main_menu_open() ? 1 : 0; }
extern "C" int jsp_ac_on_charsel(void) { return on_charsel() ? 1 : 0; }
extern "C" int jsp_ac_on_stagesel(void) { return on_stagesel() ? 1 : 0; }
extern "C" int jsp_ac_charsel_slot(void) { return on_charsel() ? (int)charsel_cursor() : -1; }   /* Character Select's slot cursor (setup slot numbers: 1 = Player 1's partner) */
extern "C" int jsp_ac_main_list_open(void) { return main_list_open() ? 1 : 0; }
extern "C" int jsp_ac_menu_page(void) { return mp_on() ? mp_page_now() : 1; }   /* 1 = the game's rows (Battle Modes page or the old menu) */
extern "C" void jsp_set_two_players(int on) { if (g_two_players != (on != 0)) { std::printf("[pad] %s (feature)\n", on ? "2 Players: player 2's pad counts" : "1 Player: player 2's pad off"); std::fflush(stdout); } g_two_players = on != 0; }
/* for feat_training_opts.cpp and feat_training_menu.cpp */
/* 1 = the game runs for rollback play: the feature files (Training options and menu, Arcade for 2 Players) write the game's memory and
 * press buttons from the host's clock, so they do nothing then (they ask on every call). Rules: jsp_feature_gate.h. */
extern "C" int jsp_session_on(void)
{
    /* the whole run when the game was started for rollback play (JSP_ROLLBACK: its menus and Character Select set the match up, the
     * session itself begins only at the fight), a running session (g_ko_track), and the rollback core's re-run ticks */
    /* FIX (merge of main into the test line): the lobby start (NC_NATIVE, the tester default: JSP_ROLLBACK=1 with no role key) is not a rollback
     * run as a whole: its sessions open only in the game's own Online Battle rooms, so Free Battle, Training and Arcade stay offline there and
     * only a running session (g_ko_track) or a re-run tick turns them off. A start-up role (LISTEN / JOIN / VIA / bench) still is. */
    static const bool env = jpfg::rollback_env_on(std::getenv("JSP_ROLLBACK"));
    return jpfg::session_on(env, env && jsp_net_boot_lobby() != 0, g_ko_track != 0, jsp_stepper_in_replay() != 0) ? 1 : 0;
}
/* 1 = rollback is on for this run at all (JSP_ROLLBACK, the lobby start included). */
extern "C" int jsp_rollback_capable_run(void) { static const bool v = jpfg::rollback_env_on(std::getenv("JSP_ROLLBACK")); return v ? 1 : 0; }
/* FIX (review of the upstream merge, finding 1): feat_model_preview.cpp's switch. The viewer decides once, at the first pad read at boot, and
 * changes the menus' heap layout then, so it keeps upstream's whole-run rule: off in any run with rollback on, the lobby start included
 * (jpfg::model_viewer_on). setting = MODEL_PREVIEW (1 = on). One log line when the setting asked for it and the run refuses it. */
extern "C" int jsp_model_viewer_allowed(int setting)
{
    const bool rb = jsp_rollback_capable_run() != 0;
    const bool on = jpfg::model_viewer_on(setting, rb);
    static bool said = false;
    if (setting == 1 && !on && !said) { said = true; std::printf("[modelpv] Model Viewer off for this run: rollback is on (JSP_ROLLBACK; the two PCs must not differ in the menus' heap layout)\n"); std::fflush(stdout); }
    return on ? 1 : 0;
}
/* for jsp_ghost_rec.cpp (read only): intros over, the stage and time limit Stage Select left (-1 not seen) */
extern "C" int jsp_ghost_p1_can_move(void) { return g_p1_can_move.load() ? 1 : 0; }
extern "C" int jsp_ghost_stage(void) { return g_ghost_stage; }
extern "C" int jsp_ghost_time_limit(void) { return g_ghost_time; }
extern "C" int jsp_ghost_training(void) { return training_active() ? (g_tb_mode ? 2 : 1) : 0; }   /* for jsp_ghost.cpp's mode allow-list (read only) */
extern "C" int jsp_tr_session(void) { return jsp_session_on(); }
extern "C" int jsp_tr_two_players(void) { return g_two_players ? 1 : 0; }
extern "C" int jsp_tr_active(void) { return training_active() && !g_tb_mode && !jsp_tr_session() ? 1 : 0; }   /* plain Training (not Turn-based), and no online session */
extern "C" int jsp_tr_fight(void) { return training_fight_scene() ? 1 : 0; }
extern "C" int jsp_tr_paused(void) { return pause_up() ? 1 : 0; }
/* The fighters taking part, found once per fight as the Group Camera does.
 * ASSUMPTION (measured on the US disc, not read from the game's code): health objects and fighter cameras are made in slot order,
 * Player 1's first, so the n lowest addresses of each, in order, belong to the n setup slots that take part, in order; and a fighter's
 * place is the nearest record before its health object with the two 1.0 words and the camera's x and z (tb_find_place).
 * The kept answer is thrown away when a camera has lost its class or a place its two 1.0 markers; the caller checks the markers
 * again before every write (feat_training_opts.cpp put). */
extern "C" int jsp_tr_fighters(uint32_t* health, uint32_t* place, int* slot, int* team, int max)
{
    struct F { int slot, team; uint32_t health, cam, place; };
    static F f[4]; static int nf = 0;
    if (nf) { bool ok = true; for (int k = 0; k < nf; k++) if (vm_read32(f[k].cam) != k_cam_vt || vm_read32(f[k].place + 0x0Cu) != 0x3F800000u || vm_read32(f[k].place + 0x1Cu) != 0x3F800000u) ok = false; if (!ok) nf = 0; }
    if (!nf) {
        int slots[4], n = 0;
        for (int q = 0; q < 4; q++) if (vm_read32(setup_field(q, 0x08)) != 2) slots[n++] = q;
        if (n < 2) return 0;
        uint32_t hs[4] = { 0, 0, 0, 0 }, cams[4] = { 0, 0, 0, 0 };
        int nh = 0, nc = 0;
        for (int i = 0; i < g_bal_nobj; i++) nh = tb_lowest(g_bal_obj[i], hs, n, nh);
        const unsigned long long now = GetTickCount64();
        for (const FreeCamObj& c : g_cam_objs) if (c.obj && now - c.ms <= 500 && vm_read32(c.obj) == k_cam_vt) nc = tb_lowest(c.obj, cams, n, nc);
        if (nh < n || nc < n) return 0;
        F g[4];
        for (int k = 0; k < n; k++) {
            g[k] = F{ slots[k], (int)vm_read32(setup_field(slots[k], 0x10)), hs[k], cams[k], tb_find_place(hs[k], cams[k]) };
            if (!g[k].place) return 0;
        }
        for (int k = 0; k < n; k++) f[k] = g[k];
        nf = n;
    }
    int n = 0;
    for (; n < nf && n < max; n++) { health[n] = f[n].health; place[n] = f[n].place; slot[n] = f[n].slot; team[n] = f[n].team; }
    return n;
}
extern "C" int jsp_tr_dummy_pads(uint32_t* pads, int max) { int n = 0; for (; n < g_ndummy && n < max; n++) pads[n] = g_dummy_pads[n]; return n; }
/* GT0 (feat_ghost_training.cpp, every tick of a ghost match): the opponent is never the training dummy. A pad the dummy rule handed to the
 * human driver (Stand: +0x18 / +0x1FC = 1) goes back to the CPU driver (3), so the AI driver keeps being called for that unit (the ghost's
 * route on its CPU slot, feat/ghost-p2); the list is cleared so its getters answer again. Returns how many pads were put back. */
/* FIX (pre-merge review G2): the pads handed back are remembered (with their dummy values) so jsp_tr_redummy can make them the dummy again
 * when a drill ends without a Restart (End drill) or ghost mode is left; a fight end forgets them with the pads (training_reset). */
extern "C" int jsp_tr_undummy(void)
{
    int n = 0;
    for (int k = 0; k < g_ndummy; k++) {
        const uint32_t o = g_dummy_pads[k];
        if (o >= 0x10000u && o < 0xF0000000u && vm_read32(o) == 0x00875858u && vm_read32(o + 0x18) != 3) {
            bool have = false; for (int j = 0; j < g_nundummied; j++) if (g_undummied[j] == o) have = true;
            if (!have && g_nundummied < 4) { g_undummied[g_nundummied] = o; g_undummied_v18[g_nundummied] = vm_read32(o + 0x18); g_undummied_v1fc[g_nundummied] = vm_read32(o + 0x1FC); g_nundummied++; }
            vm_write32(o + 0x18, 3); vm_write32(o + 0x1FC, 3); n++;
        }
    }
    g_ndummy = 0;
    return n;
}
/* review G2: the pads jsp_tr_undummy handed to the CPU driver are the training dummy again (their old driver values, back on the dummy
 * list so its getters go quiet again). Only in practice rules (never in a ghost match). Returns how many were put back. */
extern "C" int jsp_tr_redummy(void)
{
    if (!training_practice_rules()) return 0;
    int n = 0;
    for (int j = 0; j < g_nundummied; j++) {
        const uint32_t o = g_undummied[j];
        if (o < 0x10000u || o >= 0xF0000000u || vm_read32(o) != 0x00875858u) continue;
        vm_write32(o + 0x18, g_undummied_v18[j]); vm_write32(o + 0x1FC, g_undummied_v1fc[j]);
        bool have = false; for (int k = 0; k < g_ndummy; k++) if (g_dummy_pads[k] == o) have = true;
        if (!have && g_ndummy < 4) g_dummy_pads[g_ndummy++] = o;
        n++;
    }
    g_nundummied = 0;
    return n;
}
/* The battle numbers its fighters differently from the setup slots: unit 0 Player 1, unit 1 the other team's first fighter (slot 2),
 * unit 2 Player 1's partner (slot 1), unit 3 the other team's second (slot 3). */
extern "C" int jsp_tr_unit_of_slot(int slot) { return slot == 0 ? 0 : slot == 2 ? 1 : slot == 1 ? 2 : 3; }
/* the first CPU fighter's stars as Character Select left them: 0 the training dummy, 1-5 */
extern "C" int jsp_tr_cpu_stars(void)
{
    for (int k = 0; k < 4; k++) {
        if (vm_read32(setup_field(k, 0x08)) == 2 || vm_read32(setup_field(k, 0x00)) != 2) continue;
        if (g_dummy[k] && vm_read32(setup_field(k, 0x18)) == 0) return 0;
        const uint32_t lv = vm_read32(setup_field(k, 0x18));
        return lv <= 4 ? (int)lv + 1 : 1;
    }
    return 0;
}
/* feat_training_opts.cpp's key line carries the Training readout (see readout_tick): the readout's box inside that file's drawing,
 * s = the picture's height / 720. 1 = drawn. */
extern "C" int jsp_tr_readout_draw(float s)
{
    std::string l1, l2;
    {
        std::lock_guard<std::mutex> lk(g_readout_mu);
        if (!g_readout_show) return 0;
        l1 = g_readout.line1(); l2 = g_readout.line2();
    }
    readout_box(l1, l2, s);
    std::lock_guard<std::mutex> lk(g_readout_mu);
    g_readout.drawn(l1 + "\n" + l2);
    return 1;
}
/* for feat_training_menu.cpp: the game's pause menu while it is open: its depth (0 the pause list, 1 a Yes / No box) and
 * the selected row counting from 1 (Close menu 1, Skill table 2, Restart 3, Re-select 4, Return to main menu 5) */
extern "C" int jsp_tr_pause_info(int* depth, int* row)
{
    if (!pause_up() || vm_read32(g_pause_obj) != k_pause_vt) return 0;
    const uint32_t d = vm_read32(g_pause_obj + 0x3AC);
    if (d > 8) return 0;
    *depth = (int)d; *row = (int)vm_read32(g_pause_obj + 0x3C + d * 0x58 + 4);
    return 1;
}
/* puts the pause list's selector on a row (the selector is not drawn under the Training menu's windows) */
extern "C" void jsp_tr_pause_set_row(int row)
{
    if (!pause_up() || vm_read32(g_pause_obj) != k_pause_vt || row < 1 || row > 8) return;
    const uint32_t d = vm_read32(g_pause_obj + 0x3AC);
    if (d == 0) vm_write32(g_pause_obj + 0x3C + 4, (uint32_t)row);
}
/* the Training settings of this file: 0 Unlimited Stamina, 1 Free Camera, 2 Hide HUD, 3 Group Camera; set -1 reads */
extern "C" int jsp_tr_flag(int which, int set)
{
    bool* f = which == 0 ? &g_set_stamina : which == 1 ? &g_set_freecam : which == 2 ? &g_set_hidehud : which == 3 ? &g_set_groupcam : nullptr;
    if (!f) return 0;
    if (set >= 0 && *f != (set != 0)) { *f = set != 0; std::printf("[pause] %s %s (Training menu)\n", which == 0 ? "Unlimited Stamina" : which == 1 ? "Free Camera" : which == 2 ? "Hide HUD" : "Group Camera", *f ? "on" : "off"); std::fflush(stdout); }
    return *f ? 1 : 0;
}
extern "C" int jsp_tr_has_groupcam(void) { return kExp ? 1 : 0; }

/* Impossible AI: entry/leave hooks from port/lift_game_hooks.json (lifter --fn-hooks, with the LOD hooks).
 * Hit receivers (vtable 0x00875108): +0x18 the battle unit index; some fighters have a second receiver with the same
 * +0x18, marked by +0x08 -> +0x08 = 1, which must not stand for the fighter. +0x1F8 defence type (0 none, 1 guard,
 * 2 caught: no damage and no reaction, 3 untouchable), +0x1FC mode (3 = from every side, as a held guard), +0x200 the
 * kinds of attack it covers (3 = body attacks and projectiles), +0x214/+0x218 the Just Guard timing and window, +0x22C
 * the hit records waiting this frame. Battle unit records: world + 0x60 + 0x94 * index (+0x0C team, +0x20 3 = a CPU). */
static bool imp_heap(uint32_t a) { return a >= 0x10000000u && a < 0x20000000u && !(a & 3); }
static bool imp_recv_primary(uint32_t r)
{
    const uint32_t p = vm_read32(r + 0x08);
    return !imp_heap(p) || vm_read32(p + 0x08) == 0;
}
static int imp_bits_for_recv(uint32_t r, uint32_t* idx_out = nullptr)
{
    if (!imp_heap(r) || vm_read32(r) != 0x00875108u) return 0;
    const uint32_t idx = vm_read32(r + 0x18);
    if (idx_out) *idx_out = idx;
    const uint32_t w0 = vm_read32(0x008D3888u - 0x7A90u), world = (w0 >= 0x00010000u && w0 < 0x30000000u) ? vm_read32(w0) : 0u;
    if (idx >= 6 || !imp_heap(world)) return 0;
    const uint32_t rec = world + 0x60u + 0x94u * idx;
    return vm_read32(rec + 0x20) == 3u ? imp_bits_for(idx, vm_read32(rec + 0x0C)) : 0;
}
static volatile uint32_t g_recv_by_idx[8];                /* each fighter's hit receiver by battle unit index */
static volatile unsigned long long g_counter_until[8];   /* that fighter showed a counter stance or Just Guard window until then */

/* func_00082464 sets a hit receiver's defence for the frame. After the game has set it, an Impossible CPU without a
 * defence this frame gets a guard (bit 2); the game's own defence (a real guard, a counter stance) stays. It also notes
 * every fighter's receiver and whether it is in a counter stance or has its Just Guard window open (for bit 512). */
static thread_local uint32_t t_imp_recv = 0;
extern "C" void jsp_imp_def_enter(ppu_context* ctx) { t_imp_recv = (uint32_t)ctx->gpr[3]; }
extern "C" void jsp_imp_def_leave(ppu_context* ctx)
{
    (void)ctx;
    const uint32_t r = t_imp_recv;
    if (!imp_heap(r) || vm_read32(r) != 0x00875108u) return;
    const uint32_t idx = vm_read32(r + 0x18);
    if (idx < 8 && imp_recv_primary(r)) {
        g_recv_by_idx[idx] = r;
        const int32_t ty = (int32_t)vm_read32(r + 0x1F8), win = (int32_t)vm_read32(r + 0x218);
        if (ty == 2 || win >= 0) g_counter_until[idx] = GetTickCount64() + 300;   /* remembered for 300 ms */
    }
    const int imp = imp_bits_for_recv(r);
    if (!(imp & 2) || vm_read32(r + 0x1F8) != 0) return;
    static int said = 0;
    if (said < 3) { said++; std::printf("[imp] guard for unit %u\n", idx); std::fflush(stdout); }
    vm_write32(r + 0x1F8, 1u); vm_write32(r + 0x1FC, 3u); vm_write32(r + 0x200, 3u);
}

/* func_00022AC0 builds an AI fighter's virtual pad word (pad +0x20; the AI unit is pad - 0xD70, unit +0x5C points back
 * at the pad). Bit 512: while its target is in a counter stance (defence type 2) or has its Just Guard window open, the
 * Impossible CPU only holds its guard (R1, 0x100) instead of attacking into the counter. */
static thread_local uint32_t t_imp_pad = 0;
extern "C" void jsp_imp_word_enter(ppu_context* ctx) { t_imp_pad = (uint32_t)ctx->gpr[3]; }
extern "C" void jsp_imp_word_leave(ppu_context* ctx)
{
    (void)ctx;
    const uint32_t pad = t_imp_pad, u = pad - 0xD70u;
    if (!imp_heap(pad) || !imp_heap(u) || vm_read32(u + 0x5C) != pad || !(vm_read32(u + 0x14) & 2u)) return;
    if (!(imp_bits_for(vm_read32(u + 0x18), vm_read32(u + 0x1C)) & 512)) return;
    const uint32_t e = vm_read32(u + 0x48), tu = imp_heap(e) ? vm_read32(e + 0x0C) : 0u, tidx = imp_heap(tu) ? vm_read32(tu + 0x18) : 99u;   /* the hate entry names the target unit */
    const uint32_t r = tidx < 8 ? g_recv_by_idx[tidx] : 0u;
    if (imp_heap(r) && vm_read32(r) == 0x00875108u && (vm_read32(r + 0x1F8) == 2u || (int32_t)vm_read32(r + 0x218) >= 0 || GetTickCount64() < g_counter_until[tidx])) {
        vm_write32(pad + 0x20, 0x100u);
        static int said = 0; if (said++ < 3) { std::printf("[imp] unit %u holds back against a counter\n", vm_read32(u + 0x18)); std::fflush(stdout); }
    }
}

/* func_000833DC (before the frame's damage) turns every just-guardable hit into a Just Guard (action 21) when the
 * receiver's window (+0x218) is open. Bit 256: when hit records wait for an Impossible CPU, the window is opened on
 * entry, so the game runs its own Just Guard (no damage, the fighter's counter if it has one). */
extern "C" void jsp_jg_check_enter(ppu_context* ctx)
{
    const uint32_t r = (uint32_t)ctx->gpr[3];
    if ((imp_bits_for_recv(r) & 256) && (int32_t)vm_read32(r + 0x22C) > 0 && (int32_t)vm_read32(r + 0x214) >= 0) {
        vm_write32(r + 0x218, 0);
        static int said = 0; if (said++ < 3) { std::printf("[imp] Just Guard for unit %u\n", vm_read32(r + 0x18)); std::fflush(stdout); }
    }
}
extern "C" void jsp_jg_check_leave(ppu_context* ctx) { (void)ctx; }
/* func_00138C3C, the KO bar's logic (one bar per side, class 0x0087A2E0; +0x3C KOs shown, +0x40 KOs to win, +0x48 the
 * layout: 0 = 3 segments; +0x4C / +0x50 / +0x54 decide its sound 0x9E). The game writes the real count and limit into
 * the bar each frame (e.g. 2 of 5), and the logic cuts the limit to the layout's 3: at 2 of 5 it then saw "one KO left"
 * on one pass and not on the next, and played that sound every frame for the rest of the match (2026-11-19, testers
 * on 5 KOs). With 4 or 5 KOs to win every pass now sees the same 3-segment view: the last three KOs fill it, so
 * "one KO left" means one KO left. */
extern "C" void jsp_kobar_logic_enter(ppu_context* ctx)
{
    const uint32_t o = (uint32_t)ctx->gpr[3];
    if (g_ko_limit_now < 4 || o < 0x10000000u || o >= 0x20000000u || (o & 3) || vm_read32(o) != 0x0087A2E0u) return;
    const uint32_t side = vm_read32(o + 0x38) & 1u, ctr = g_ko_counter[side];
    if (ctr < 0x10000000u || ctr >= 0x20000000u || vm_read32(ctr) != 0x00876558u) return;
    const int count = (int32_t)vm_read32(ctr + 0x24), shown = count - (g_ko_limit_now - 3);
    vm_write32(o + 0x48, 0); vm_write32(o + 0x40, 3); vm_write32(o + 0x3C, (uint32_t)(shown < 0 ? 0 : shown > 3 ? 3 : shown));
}
extern "C" void jsp_kobar_logic_leave(ppu_context* ctx) { (void)ctx; }
/* func_004897A8 (play a sound: r5 the sound id; it returns at once for an id past the bank's count). The KO bar calls it
 * from 0x00138EC8 with sound 0x9E. With 4 or 5 KOs to win the game updates the bar from two places with different
 * numbers (the real count and limit, and the 3-segment view), so the bar kept deciding its state had changed and played
 * the sound every frame (2026-11-19: testers hear the KO sound repeat with 4 and 5 KOs). Here the sound plays once per
 * KO a side really scores: a repeat with no new KO on that side's counter gets an id past the bank (0xFFFFFFFF), which
 * the function skips. */
static int32_t g_ko_sound_at[2] = { -1, -1 };
static uint32_t g_ko_sound_ctr[2] = { 0, 0 };
static void ko_sound_gate(ppu_context* ctx)
{
    if ((uint32_t)ctx->lr != 0x00138EC8u || g_ko_limit_now < 4) return;
    const uint32_t o = (uint32_t)ctx->gpr[28];   /* the bar, in func_00138C3C */
    if (o < 0x10000000u || o >= 0x20000000u || (o & 3) || vm_read32(o) != 0x0087A2E0u) return;
    const uint32_t side = vm_read32(o + 0x38) & 1u, ctr = g_ko_counter[side];
    if (ctr < 0x10000000u || ctr >= 0x20000000u || vm_read32(ctr) != 0x00876558u) return;
    const int32_t count = (int32_t)vm_read32(ctr + 0x24);
    if (g_ko_sound_ctr[side] != ctr) { g_ko_sound_ctr[side] = ctr; g_ko_sound_at[side] = 0; }   /* a new fight: none yet (the bar plays nothing at 0) */
    if (count != g_ko_sound_at[side]) { g_ko_sound_at[side] = count; return; }   /* a real KO: the sound plays */
    ctx->gpr[5] = 0xFFFFFFFFu;   /* the same KO again: skipped */
}
extern "C" void jsp_kosnd_enter(ppu_context* ctx) { ko_sound_gate(ctx); }
extern "C" void jsp_kosnd_leave(ppu_context* ctx) { (void)ctx; }

extern "C" void jsp_lod_initialize_enter(ppu_context* ctx)
{
    if (jsp_lod_hooks_active()) lod_baseline_reset((uint32_t)ctx->gpr[3]);
}
extern "C" void jsp_lod_retire_enter(ppu_context* ctx)
{
    if (jsp_lod_hooks_active()) lod_baseline_reset((uint32_t)ctx->gpr[3]);
}
extern "C" void jsp_lod_select_enter(ppu_context* ctx)
{
    if (jsp_lod_hooks_active()) lod_select_hook((uint32_t)ctx->gpr[3]);
}
extern "C" void jsp_lod_hook_leave(ppu_context* ctx) { (void)ctx; }
extern "C" void jsp_lod_lifetime_reset(void)
{
    std::lock_guard<std::mutex> lock(g_lod_mutex);
    g_lod_orig.clear();
    g_lod_idle_generation.store(-1,std::memory_order_release);
}

extern "C" void jsp_register_game_overrides(void)
{
    /* v0.19: no cellGame install overrides (see the top of this file) */
    (void)h_data_check; (void)h_create_game_data; (void)h_content_permit;
    const char* pt = std::getenv("PC_TEXT");
    if (!pt || pt[0] != '0') {
        g_spu_put_hook_img = pc_text_put;   /* found by the text itself (no guest address): every disc */
    }
    /* Everything below reads or writes guest state at US 1.00 addresses (scene step 0x0094DEC4, the menus' cursors, Training, the
     * Impossible CPU, the HUD size and edge smoothing's fight test, Exit Game, the menu mouse and jump). An EU build installs none of it:
     * the game runs as on the console, with the PC wording of the save texts (above). jsp_region.h. */
    if (!jsp_game_is_us()) {
        /* One line per feature that would be on (or was switched on): those on by default always, the rest when their setting asks for them.
         * The opt-in ones with their own file log there (Unlock everything, the roster, rollback, AUTO_FIGHT, Port Settings). */
        struct Off { const char* what; const char* key; bool on_by_default; float neutral; };   /* neutral: the value that changes nothing */
        static const Off k_off[] = {
            { "Two-page Main Menu", "MENU_PAGES", true, 0.0f }, { "3v3 Free Battle", "SIX", true, 0.0f }, { "Model Viewer on Character Select", "MODEL_PREVIEW", false, 0.0f },
            { "Arcade for 2 Players", "ARC_COOP", true, 0.0f }, { "Training options", "TRAIN_OPTS", true, 0.0f }, { "Training menu (Hide HUD, readout, 2 Players Training)", "TRAIN_MENU", true, 0.0f },
            { "Training Mode and Impossible Mode rows", "TRAINING_MODE", true, 0.0f }, { "Exit Game", "EXIT_OPTION", true, 0.0f },
            { "Menu mouse and d-pad jump", "MENU_JUMP", true, 0.0f }, { "KO count option (Stage Select)", nullptr, true, 0.0f }, { "Fight HUD size", "UI_SCALE", false, 1.0f }, { "Edge smoothing", "AA_MODE", false, 0.0f },
            { "Sharpening", "SHARPEN", false, 0.0f }, { "FPS counter", "FPS_COUNTER", false, 0.0f }, { "Shadow distance", "SHADOW_RANGE", false, 1.0f },
            { "Model detail", "MODEL_DETAIL", false, 1.0f }, { "Object draw distance", "OBJECT_DISTANCE", false, 1.0f },
        };
        for (const Off& o : k_off) {
            char v[32] = "";
            const bool set = o.key && jsp_setting_get(o.key, v, sizeof v) != 0;   /* no key: no switch, always on */
            /* AA_MODE is a word (off, fxaa, fxaa2, smaa): atof gives 0 for every one, so a word other than "off" counts as asked */
            const bool word = set && (v[0] < '0' || v[0] > '9') && v[0] != '-' && v[0] != '.';
            /* switched off: 0, off or false in any case (no shared helper parses these; the features themselves test v[0] == '0') */
            const bool off_word = set && (!std::strcmp(v, "0") || !_stricmp(v, "off") || !_stricmp(v, "false") || v[0] == '0');
            const bool asked = o.on_by_default ? !off_word
                                               : set && v[0] && (word ? std::strcmp(v, "off") != 0 : (float)std::atof(v) != o.neutral);
            if (asked) std::fprintf(stderr, "[game] %s%s%s%s: " JSP_NOT_THIS_DISC "\n", o.what, o.key ? " (" : "", o.key ? o.key : "", o.key ? ")" : "");
        }
        return;
    }
    const char* xo = std::getenv("EXIT_OPTION");
    if (!xo || xo[0] != '0') g_exit_filter_on = true;
    if (g_exit_filter_on || mp_on()) g_tex_patch_hook = tex_patch_all;   /* Exit Game label and the two-page menu's pictures */
    { const char* tr = std::getenv("TRAINING_TEST");
      if (tr && tr[0] == '1') g_training_test = true; }
    { const char* fb = std::getenv("TRAINING_MODE");   /* TRAINING_MODE=0: no Free Battle box */
      if (fb && fb[0] == '0') g_free_battle_box = false; }
    if (jsp_ghost_rec_install) jsp_ghost_rec_install();   /* JSP_GHOST_RECORD=1 sets g_ghost_rec_on; off: nothing */
    g_ppu_icall_hook = training_icall;
    g_rsx_copy_rects = training_copy_rects;
    g_rsx_stamp = stage_lock_stamp;
    g_rsx_tint_rects = impossible_tint_rects;   /* toolkit 2920: the Impossible CPU's stars */
    if (kExp) g_rsx_cutout = gc_cutout;   /* see-through scenery: Group Camera */
    fps_counter_apply();   /* FPS_COUNTER=1: the counter; live, the in-game Graphics page switches it */
    g_cellpad_filter = game_pad_filter;
    g_cellpad_rstick_filter = freecam_rstick;
    const char* ma = std::getenv("MENU_ARROWS_DPAD");
    if (!ma || ma[0] != '0') g_pad_arrows_dpad = arrows_press_dpad;
    g_pad_mouse_look = in_fight;
    g_pad_mouse_menus = in_mouse_menus;
    g_pad_menu_layout = menu_layout;
    { const char* mj = std::getenv("MENU_JUMP");   /* MENU_JUMP=0: step with the d-pad instead */
      if (!mj || mj[0] != '0') g_pad_menu_jump = menu_jump; }
    g_rsx_ui_scale = ui_scale;
    g_rsx_aa_mode = aa_mode;
    g_rsx_atmos_mode = atmos_mode;   /* 8061: inert unless an ATMOS_* option is on (the backend checks) */
}
