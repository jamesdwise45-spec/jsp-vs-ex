// ENHANCEMENT (Training menu in the game's own look; the owner 2026-11-29: "Redo all in game art", no Fira): the two-window Training pause
// menu (feat_training_menu.cpp) and the Battle Modes page's "Training Mode" row label (feat_menu_pages.cpp), painted ONLY from the game's own
// art, decoded at run time from the player's disc copy, and the game's system font SpFt:
//   - windows: the pause panel 9-slice (pause_pl_000..008), its header rule (pause_line_000), the row band (pause_gurade_000), the cursor
//     sweep and its line (pause_cursor_000, pause_cursorline_000): jsp_pick_art.h's Art;
//   - CPU Level stars: Character Select's COM-level stars, the empty row com_star_emp_000 and the lit star com_star_000 (load_extra below);
//   - value arrows: Character Select's window arrow window_yazirushi_000 (mirrored for Left, turned for the scroll marks);
//   - the button legend: the guide strip (main_guide_000..002) with the game's button glyphs (pad_texture.srd), as the game's menus;
//   - every word in SpFt; the rows the game itself has (Skill table, Re-select character(s), Return to main menu) and the legend words
//     (Confirm, Back, Switch, Close menu) are the game's own strings (V_Pause PAU_*, I_Button BUT_*), read from its message tables.
// Nothing is code-drawn: no panel, star, band or arrow shape and no overlay (Fira) text. A piece the disc did not give makes usable() false,
// and the caller then keeps the game's own pause menu (its Training settings row, drawn by the game) instead of a drawn stand-in.
// Header only and pure (no Windows, toolkit or game calls); host-tested by installer/tools/train_skin_test.cpp with synthetic art. No game
// data is kept in the repository: only names and format rules.
//
// GHOST EXTENSION POINT: the menu model (Model / build_model) takes a `ghost_rows` count from the caller. 0 (today, and always while no
// ghost code is in the build) = no Ghost category. The GT0 lane fills it from feat_ghost_training.cpp through the weak hooks declared in
// feat_training_menu.cpp (jsp_ghost_menu_*); the category then sits right after "CPU Settings" and is painted like every other one.
#ifndef JSP_TRAIN_SKIN_H
#define JSP_TRAIN_SKIN_H

#include "jsp_pick_skin.h"
#include "jsp_label_face.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace jptskin {

using jpart::Bytes;
using jpart::Image;
using jpskin::Canvas;

// ---- the pieces of Character Select the menu adds to jsp_pick_art.h's set ---------------------------------------------------------------
// $TXR format 0x05: 16-bit A4 R4 G4 B4, big-endian, rows (Character Select's com_star_emp_000 and star_sitazi_000; a desk decode on the US
// disc: every other reading gives broken colours)
inline Image decode_argb4444(const uint8_t* d, size_t n, int w, int h)
{
    Image im;
    if (!jpart::tex_dims_ok(w, h) || n < size_t(w) * size_t(h) * 2) return im;
    im.w = w; im.h = h; im.px.resize(size_t(w) * size_t(h) * 4);
    for (size_t i = 0; i < size_t(w) * size_t(h); i++) {
        const uint32_t x = uint32_t(d[2 * i]) << 8 | d[2 * i + 1];
        uint8_t* o = &im.px[i * 4];
        o[0] = uint8_t((x >> 8 & 15) * 17); o[1] = uint8_t((x >> 4 & 15) * 17); o[2] = uint8_t((x & 15) * 17); o[3] = uint8_t((x >> 12 & 15) * 17);
    }
    return im;
}
inline Image srd_image16(const Bytes& srd, const Bytes& srdv, const std::string& name)
{
    for (const jpart::TexInfo& t : jpart::srd_textures(srd)) {
        if (t.name != name) continue;
        if (t.fmt != 0x05) return jpart::decode_tex(t, srdv);
        if (uint64_t(t.off) + t.len > srdv.size()) return Image();
        return decode_argb4444(srdv.data() + t.off, t.len, t.w, t.h);
    }
    return Image();
}
inline Image mirror_x(const Image& s)
{
    Image o = s;
    if (!s.ok()) return o;
    for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) std::copy_n(&s.px[(size_t(y) * s.w + x) * 4], 4, &o.px[(size_t(y) * s.w + (s.w - 1 - x)) * 4]);
    return o;
}
// a quarter turn: cw = clockwise (the right-pointing arrow then points down)
inline Image turn(const Image& s, bool cw)
{
    Image o;
    if (!s.ok()) return o;
    o.w = s.h; o.h = s.w; o.px.resize(s.px.size());
    for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
        const int nx = cw ? s.h - 1 - y : y, ny = cw ? x : s.w - 1 - x;
        std::copy_n(&s.px[(size_t(y) * s.w + x) * 4], 4, &o.px[(size_t(ny) * o.w + nx) * 4]);
    }
    return o;
}
// The centres (x, in picture pixels) of the n stars of the empty-star row: the columns that are solid across its middle band (the stars' soft
// shadows touch at the top and bottom, a desk look at the US disc), cut into runs; n runs = found.
inline std::vector<float> slot_centres(const Image& row, int n = 5)
{
    std::vector<float> c;
    if (!row.ok()) return c;
    int start = -1;
    const int y0 = row.h * 2 / 5, y1 = std::max(y0 + 1, row.h * 3 / 5);
    for (int x = 0; x <= row.w; x++) {
        bool any = false;
        if (x < row.w) for (int y = y0; y < y1 && !any; y++) any = row.px[(size_t(y) * row.w + x) * 4 + 3] > 128;
        if (any && start < 0) start = x;
        if (!any && start >= 0) { c.push_back((start + x - 1) * 0.5f + 0.5f); start = -1; }
    }
    if (int(c.size()) != n) c.clear();
    return c;
}
// GHOST WORKSHOP (lane 5b; GHOST_WORKSHOP_ART_UPGRADE.md 2): the game's own frames, gauges and digit faces the Workshop's card and panel use.
// Every piece optional: a missing one keeps the plainer look (the pause panel, Options' volume bar, SpFt), never a drawn stand-in.
struct WsArt {
    Image info_pl;                       // player_info pl_000: the online Player Info card (dark green, gold header slab, stripe rows)
    Image waku_gold, waku_mask;          // online room waku_l_001 (gold slanted portrait frame) and its mask waku_l_mask_000
    Image bar_long;                      // online room pl_ar_long_000: the dark slanted label bar
    Image st_base, st_fill, st_frame, st_mark;   // the fight HUD's stamina gauge: base, orange fill, frame; battle_st_memory_000 (the floor mark)
    Image st_cyan, st_gold;              // its other fills: battle_guage_st_kidame (cyan), battle_guage_st_seal (yellow) - the Move odds bars
    Image g_track, g_cyan, g_gold;       // Results: battle_result_gauge_s_000 track, _001 cyan, _002 yellow fill (16 px high, native)
    Image line;                          // Results: battle_result_line_000 (soft white rule)
    Image num_s[11];                     // Results: battle_result_bonus_num_s_000..009 chrome italic digits, _010 '/'
    Image time[11];                      // the fight timer's gold italic digits time_000..009, time_010 '.'
    bool gauge_ok() const { return st_base.ok() && st_fill.ok() && st_frame.ok(); }
    bool bars_ok() const { return g_track.ok() && g_cyan.ok() && g_gold.ok(); }
    bool num_ok() const { for (int i = 0; i < 10; i++) if (!num_s[i].ok()) return false; return true; }
    bool time_ok() const { for (int i = 0; i < 10; i++) if (!time[i].ok()) return false; return true; }
};
// ---- 5c loads (lane 5c, the Workshop dialog's own pieces; optional: a missing one keeps the plainer look, never a blank) ----------------
struct Ws5cArt {
    Image set_pl[3], set_ef[2];   // Customize's "Set" hex button plate: left cap, right cap, middle (set_pl_000 / 001 / 002) and its rim glow
                                  // (set_pl_ef_000 left cap, mirrored for the right; set_pl_ef_001 middle); costomize_before_after_US.srd
    Image title_pl;               // mm_menu_title_pl_000: the in-game menu bar's title plate (flame emblem built in), mm_menu_bar_US.srd
    Image digit_gold[11];         // time_000..009 (+ time_010 '.'): the fight timer's gold italic digits, battle_time_US.srd
    Image digit_chrome[10];       // battle_result_bonus_num_l_000..009: the results' chrome italic digits, battle_result_US.srd
    Image gauge[5];               // battle_result_gauge_s_000 track, _001 cyan, _002 yellow, _003 red, _004 white fill (128 x 16)
    Image gauge_ef;               // battle_result_gauge_s_ef_000: the glow at a filling gauge's head
    Image step_no[5];             // number_000..004: Customize's brushed "01".."05" (the setup's step numerals), customize_deck_US.srd
    Image info_pl, bar_long;      // info_pl_000 (the online search result's info panel), pl_ar_long_000 (a dark slanted label bar)
    Image line;                   // battle_result_line_000: the results' soft rule
    Image hatena;                 // hatena_000: the online lobby's chrome "?" (the help line's Why?), online_charasele_lobby_US.srd
    bool buttons_ok() const { return set_pl[0].ok() && set_pl[1].ok() && set_pl[2].ok(); }
    bool rim_ok() const { return set_ef[0].ok() && set_ef[1].ok(); }
    bool digits_gold_ok() const { for (int i = 0; i < 10; i++) if (!digit_gold[i].ok()) return false; return true; }
    bool digits_chrome_ok() const { for (const Image& i : digit_chrome) if (!i.ok()) return false; return true; }
    bool gauge_ok() const { return gauge[0].ok() && gauge[1].ok() && gauge[2].ok(); }
    bool steps_ok() const { for (const Image& i : step_no) if (!i.ok()) return false; return true; }
};
// ---- 5e loads (lane 5e: the guided setup's and the Coming next card's own pieces; each optional: missing = the plainer look, never a blank)
struct Ws5eArt {
    Image chip[3];                // vr_challenge_pl_000 (arrow-in cap), _001 (middle), _002 (arrow-out cap): Victory Road's step chips, vr_detail_US.srd
    Image mark, check;            // vr_rule_base (an empty hexagon), vr_rule_check (its red check): Victory Road's rule marks
    Image cleared;                // vr_cleared_waku_000: Victory Road's red-gold "cleared" rule
    Image frame, frame_mask;      // pl_chara_l_000 (the online room's gold slanted portrait frame) and pl_chara_l_mask_000, online_room_US.srd
    Image name_pl;                // waku_name_000: Character Select's name plate under a portrait, characterselect_waku_US.srd
    bool chips_ok() const { return chip[0].ok() && chip[1].ok() && chip[2].ok(); }
    bool marks_ok() const { return mark.ok() && check.ok(); }
    bool frame_ok() const { return frame.ok() && frame_mask.ok(); }
};
struct Extra {
    Image star_on;            // com_star_000: one lit COM-level star
    Image star_row;           // com_star_emp_000: the row of five empty stars
    std::vector<float> slot;  // the centres of star_row's five stars
    Image arrow_r, arrow_l, arrow_up, arrow_dn;   // window_yazirushi_000 and its mirror / turns
    Image btn_select, btn_triangle, btn_square, btn_r1;   // pad_texture.srd glyphs the in-fight key line needs (Cross / Circle are Art.pad)
    // GHOST WORKSHOP (lane 5b): the Workshop guide strip's other glyphs (Start: pad_texture.srd; L1: the online title set's shougou.srd), the
    // grey empty chevron (level_010 is not in the Options set we read: the lit one greyed stands in), and the Character Select card set's
    // portraits when found (else the ghost card shows the name in the gold face in a chip of the pause panel)
    Image btn_l1, btn_start;
    std::map<int, Image> portrait;   // character id -> _rgb8_256_chara_ico_NNN (optional)
    Image chip_frame;                // _rgb8_chip_waku_006 (optional)
    WsArt ws;                        // GHOST WORKSHOP (lane 5b): frames, gauges, digits (load_ws_art)
    Ws5cArt w5c;                     // 5c loads: the Workshop dialog's pieces (lane 5c, load_extra's last sub-block)
    std::map<std::string, Image> ws5d;   // GHOST WORKSHOP (lane 5d): the ghost card's extra art by texture name (optional; load_extra's 5d loads)
    Ws5eArt w5e;                     // 5e loads: the setup / Coming next pieces (lane 5e, load_extra's last sub-block)
    bool keys_ok() const { return btn_select.ok() && btn_triangle.ok() && btn_square.ok() && btn_r1.ok(); }
    bool stars_ok() const { return star_on.ok() && star_row.ok() && slot.size() == 5; }
    bool arrows_ok() const { return arrow_r.ok() && arrow_l.ok() && arrow_up.ok() && arrow_dn.ok(); }
    std::string summary() const { return std::string("COM stars ") + (stars_ok() ? "yes" : "no") + ", value arrow " + (arrows_ok() ? "yes" : "no") + ", key glyphs " + (keys_ok() ? "yes" : "no"); }
};
inline void extra_from(Extra& e, const Image& star_on, const Image& star_row, const Image& arrow)
{
    e.star_on = star_on; e.star_row = star_row; e.slot = slot_centres(star_row);
    e.arrow_r = arrow; e.arrow_l = mirror_x(arrow); e.arrow_up = turn(arrow, false); e.arrow_dn = turn(arrow, true);
}
// Reads the Character Select pieces (US message set, the one the port's US build shows) from partition_op_progress_ps3.cpk. Slow part: one
// CPK table of contents (~14000 rows) and two small packages; background thread.
// GHOST WORKSHOP (lane 5b): the Workshop's frames, gauges and digits (GHOST_WORKSHOP_ART_UPGRADE.md 2). Two battle UI sets (no inner package)
// and two online sets; each missing piece is logged and left empty.
inline void load_ws_art(jmods::Io& io, WsArt& w, std::vector<std::string>& log)
{
    const jmods::Archive b = jmods::load_archive(io, "partition_op_battle_ps3.cpk");
    Bytes um, uv, s, sv;
    if (!b.rows.empty() && jpart::cpk_get(io, b, "battle/battle_ui/battle_ui_US_m.pak", um) && jpart::cpk_get(io, b, "battle/battle_ui/battle_ui_US_v.pak", uv)) {
        if (jpart::stpk_get(um, "battle_guage_US.srd", s) && jpart::stpk_get(uv, "battle_guage_US.srdv", sv)) {
            w.st_base = srd_image16(s, sv, "battle_guage_st_base.png"); w.st_fill = srd_image16(s, sv, "battle_guage_st.png");
            w.st_frame = srd_image16(s, sv, "battle_guage_st_frame.png"); w.st_mark = srd_image16(s, sv, "battle_st_memory_000.png");
            w.st_cyan = srd_image16(s, sv, "battle_guage_st_kidame.png"); w.st_gold = srd_image16(s, sv, "battle_guage_st_seal.png");
        } else log.push_back("battle_guage_US: not found");
        if (jpart::stpk_get(um, "battle_result_US.srd", s) && jpart::stpk_get(uv, "battle_result_US.srdv", sv)) {
            w.g_track = srd_image16(s, sv, "battle_result_gauge_s_000.png"); w.g_cyan = srd_image16(s, sv, "battle_result_gauge_s_001.png");
            w.g_gold = srd_image16(s, sv, "battle_result_gauge_s_002.png"); w.line = srd_image16(s, sv, "battle_result_line_000.png");
            for (int i = 0; i < 11; i++) { char n[48]; std::snprintf(n, sizeof n, "battle_result_bonus_num_s_%03d.png", i); w.num_s[i] = srd_image16(s, sv, n); }
        } else log.push_back("battle_result_US: not found");
        if (jpart::stpk_get(um, "battle_time_US.srd", s) && jpart::stpk_get(uv, "battle_time_US.srdv", sv))
            for (int i = 0; i < 11; i++) { char n[32]; std::snprintf(n, sizeof n, "time_%03d.png", i); w.time[i] = srd_image16(s, sv, n); }
        else log.push_back("battle_time_US: not found");
    } else log.push_back("battle_ui_US: not read");
    const jmods::Archive p = jmods::load_archive(io, "partition_op_progress_ps3.cpk");
    Bytes om, ov, im, iv, jm, jv;
    if (!p.rows.empty() && jpart::cpk_get(io, p, "progress/online/battle/progress_scene_online_battle_US_m.pak", om) &&
        jpart::cpk_get(io, p, "progress/online/battle/progress_scene_online_battle_US_v.pak", ov)) {
        if (jpart::stpk_get(om, "online_room_US_m.pak", im) && jpart::stpk_get(ov, "online_room_US_v.pak", iv) && jpart::stpk_get(im, "online_room_US.srd", s) &&
            jpart::stpk_get(iv, "online_room_US.srdv", sv)) {
            w.waku_gold = srd_image16(s, sv, "waku_l_001.png"); w.waku_mask = srd_image16(s, sv, "waku_l_mask_000.png"); w.bar_long = srd_image16(s, sv, "pl_ar_long_000.png");
        } else log.push_back("online_room_US: not found");
        if (jpart::stpk_get(om, "online_common_set_US_m.pak", im) && jpart::stpk_get(ov, "online_common_set_US_v.pak", iv) &&
            jpart::stpk_get(im, "player_info_US_m.pak", jm) && jpart::stpk_get(iv, "player_info_US_v.pak", jv) && jpart::stpk_get(jm, "player_info_US.srd", s) &&
            jpart::stpk_get(jv, "player_info_US.srdv", sv))
            w.info_pl = srd_image16(s, sv, "pl_000.png");
        else log.push_back("player_info_US: not found");
    } else log.push_back("online_battle_US: not read");
}
inline Extra load_extra(jmods::Io& io, std::vector<std::string>& log)
{
    Extra e;
    const jmods::Archive p = jmods::load_archive(io, "partition_op_progress_ps3.cpk");
    if (p.rows.empty()) { log.push_back("partition_op_progress_ps3.cpk: " + (p.err.empty() ? std::string("no entries") : p.err)); return e; }
    Bytes m, v, pm, pv, s, sv;
    if (!jpart::cpk_get(io, p, "progress/character_select/progress_scene_character_select_US_m.pak", m) ||
        !jpart::cpk_get(io, p, "progress/character_select/progress_scene_character_select_US_v.pak", v)) { log.push_back("character_select_US: not read"); return e; }
    Image on, row, arrow;
    if (jpart::stpk_get(m, "character_select_waku_US_m.pak", pm) && jpart::stpk_get(v, "character_select_waku_US_v.pak", pv) &&
        jpart::stpk_get(pm, "characterselect_waku_US.srd", s) && jpart::stpk_get(pv, "characterselect_waku_US.srdv", sv)) {
        on = srd_image16(s, sv, "com_star_000.png"); row = srd_image16(s, sv, "com_star_emp_000.png");
    } else log.push_back("characterselect_waku_US: not found");
    if (jpart::stpk_get(m, "character_select_window_1_US_m.p", pm) && jpart::stpk_get(v, "character_select_window_1_US_v.p", pv) &&
        jpart::stpk_get(pm, "characterselect_window_1_US.srd", s) && jpart::stpk_get(pv, "characterselect_window_1_US.srdv", sv))
        arrow = srd_image16(s, sv, "window_yazirushi_000.png");
    else log.push_back("characterselect_window_1_US: not found");
    extra_from(e, on, row, arrow);
    // the key line's button glyphs: the same pad_texture.srd jsp_pick_art.h reads Cross / Circle from
    const jmods::Archive g = jmods::load_archive(io, "partition_op_game_ps3.cpk");
    Bytes am, av;
    if (!g.rows.empty() && jpart::cpk_get(io, g, "game/resident/game_resident_ALL_m.pak", am) && jpart::cpk_get(io, g, "game/resident/game_resident_ALL_v.pak", av) &&
        jpart::stpk_get(am, "pad_texture.srd", s) && jpart::stpk_get(av, "pad_texture.srdv", sv)) {
        e.btn_select = srd_image16(s, sv, "00_sys_select.png"); e.btn_triangle = srd_image16(s, sv, "04_sys_triangle.png");
        e.btn_square = srd_image16(s, sv, "03_sys_square.png"); e.btn_r1 = srd_image16(s, sv, "09_sys_r1.png");
        e.btn_start = srd_image16(s, sv, "01_sys_start.png");
    } else log.push_back("pad_texture (key glyphs): not found");
    {   // GHOST WORKSHOP: L1 (the online battle title set, as jsp_online_art.h reads it); optional (the guide then names L1 / R1 in words)
        Bytes om, ov, im, iv, ss, ssv;
        if (jpart::cpk_get(io, p, "progress/online/battle/progress_scene_online_battle_ALL_m.pak", om) &&
            jpart::cpk_get(io, p, "progress/online/battle/progress_scene_online_battle_ALL_v.pak", ov) && jpart::stpk_get(om, "online_shougou_ALL_m.pak", im) &&
            jpart::stpk_get(ov, "online_shougou_ALL_v.pak", iv) && jpart::stpk_get(im, "shougou.srd", ss) && jpart::stpk_get(iv, "shougou.srdv", ssv))
            e.btn_l1 = srd_image16(ss, ssv, "06_sys_l1.png");
        if (!e.btn_l1.ok()) log.push_back("shougou (L1 glyph): not found");
    }
    load_ws_art(io, e.ws, log);   // GHOST WORKSHOP (lane 5b)
    {   // ---- 5c loads (lane 5c): the Workshop dialog's buttons, heading plate, digits, gauges, step numerals, panels (GHOST_WORKSHOP_ART_UPGRADE.md 2)
        Ws5cArt& w = e.w5c;
        // a set two packages deep: <scene _m / _v> > <inner _m / _v pak> > <srd / srdv>
        auto deep = [&](const jmods::Archive& a, const char* scene, const char* inner, const char* srd, Bytes& s2, Bytes& v2) {
            std::string sv_ = scene; sv_.replace(sv_.rfind("_m.pak"), 6, "_v.pak");
            std::string iv_ = inner; const size_t k = iv_.rfind("_m.p"); if (k != std::string::npos) iv_.replace(k, 4, "_v.p");
            Bytes sm, svb, im, iv;
            if (jpart::cpk_get(io, a, scene, sm) && jpart::cpk_get(io, a, sv_, svb) && jpart::stpk_get(sm, inner, im) && jpart::stpk_get(svb, iv_, iv) &&
                jpart::stpk_get(im, srd, s2) && jpart::stpk_get(iv, std::string(srd) + "v", v2)) return true;
            log.push_back(std::string(srd) + " (5c): not found"); return false;
        };
        Bytes s2, v2;
        if (deep(p, "progress/customize/progress_scene_customize_US_m.pak", "customize_before_after_US_m.pak", "costomize_before_after_US.srd", s2, v2)) {
            for (int i = 0; i < 3; i++) w.set_pl[i] = srd_image16(s2, v2, "set_pl_00" + std::to_string(i) + ".png");
            for (int i = 0; i < 2; i++) w.set_ef[i] = srd_image16(s2, v2, "set_pl_ef_00" + std::to_string(i) + ".png");
        }
        if (deep(p, "progress/customize/progress_scene_customize_US_m.pak", "customize_deck_US_m.pak", "customize_deck_US.srd", s2, v2))
            for (int i = 0; i < 5; i++) w.step_no[i] = srd_image16(s2, v2, "number_00" + std::to_string(i) + ".png");
        if (jpart::stpk_get(m, "mm_menu_bar_US_m.pak", pm) && jpart::stpk_get(v, "mm_menu_bar_US_v.pak", pv) && jpart::stpk_get(pm, "mm_menu_bar_US.srd", s) &&
            jpart::stpk_get(pv, "mm_menu_bar_US.srdv", sv))
            w.title_pl = srd_image16(s, sv, "mm_menu_title_pl_000.png");
        else log.push_back("mm_menu_bar_US (5c): not found");
        if (deep(p, "progress/online/battle/progress_scene_online_battle_US_m.pak", "online_kensaku_kekka_US_m.pak", "online_kensaku_kekka_US.srd", s2, v2))
            w.info_pl = srd_image16(s2, v2, "info_pl_000.png");
        if (deep(p, "progress/online/battle/progress_scene_online_battle_US_m.pak", "online_room_US_m.pak", "online_room_US.srd", s2, v2))
            w.bar_long = srd_image16(s2, v2, "pl_ar_long_000.png");
        if (deep(p, "progress/online/battle/progress_scene_online_battle_US_m.pak", "online_charasele_lobby_US_m.pak", "online_charasele_lobby_US.srd", s2, v2))
            w.hatena = srd_image16(s2, v2, "hatena_000.png");
        const jmods::Archive b = jmods::load_archive(io, "partition_op_battle_ps3.cpk");
        Bytes bm, bv;
        if (!b.rows.empty() && jpart::cpk_get(io, b, "battle/battle_ui/battle_ui_US_m.pak", bm) && jpart::cpk_get(io, b, "battle/battle_ui/battle_ui_US_v.pak", bv)) {
            if (jpart::stpk_get(bm, "battle_time_US.srd", s2) && jpart::stpk_get(bv, "battle_time_US.srdv", v2))
                for (int i = 0; i < 11; i++) w.digit_gold[i] = srd_image16(s2, v2, std::string(i < 10 ? "time_00" : "time_0") + std::to_string(i) + ".png");
            else log.push_back("battle_time_US (5c): not found");
            if (jpart::stpk_get(bm, "battle_result_US.srd", s2) && jpart::stpk_get(bv, "battle_result_US.srdv", v2)) {
                for (int i = 0; i < 10; i++) w.digit_chrome[i] = srd_image16(s2, v2, "battle_result_bonus_num_l_00" + std::to_string(i) + ".png");
                for (int i = 0; i < 5; i++) w.gauge[i] = srd_image16(s2, v2, "battle_result_gauge_s_00" + std::to_string(i) + ".png");
                w.gauge_ef = srd_image16(s2, v2, "battle_result_gauge_s_ef_000.png");
                w.line = srd_image16(s2, v2, "battle_result_line_000.png");
            } else log.push_back("battle_result_US (5c): not found");
        } else log.push_back("battle_ui_US (5c): not read");
    }
    {   // GHOST WORKSHOP, lane 5d loads: the online search results' page bar, page digits and '/', and its gold tab light (the ghost card's page
        // tabs); optional (missing: the card's page tabs keep the plainer look)
        Bytes om, ov, im, iv, ss, ssv;
        if (jpart::cpk_get(io, p, "progress/online/battle/progress_scene_online_battle_US_m.pak", om) &&
            jpart::cpk_get(io, p, "progress/online/battle/progress_scene_online_battle_US_v.pak", ov) && jpart::stpk_get(om, "online_kensaku_kekka_US_m.pak", im) &&
            jpart::stpk_get(ov, "online_kensaku_kekka_US_v.pak", iv) && jpart::stpk_get(im, "online_kensaku_kekka_US.srd", ss) &&
            jpart::stpk_get(iv, "online_kensaku_kekka_US.srdv", ssv)) {
            std::vector<std::string> names = { "page_pl_000", "tab_light_000", "tab_000", "page_kugiri_000" };
            for (int i = 0; i < 10; i++) { char n[16]; std::snprintf(n, sizeof n, "page_%03d", i); names.push_back(n); }
            for (const std::string& n : names) { Image im5 = srd_image16(ss, ssv, n + ".png"); if (im5.ok()) e.ws5d[n] = std::move(im5); }
        }
        if (e.ws5d.empty()) log.push_back("online_kensaku_kekka_US (page tabs): not found");
    }
    {   // ---- 5e loads (lane 5e): the guided setup's step chips, rule marks, cleared rule, portrait frame and name plate (GHOST_WORKSHOP_ART_UPGRADE.md 5.1)
        Ws5eArt& w = e.w5e;
        auto deep5e = [&](const char* scene, const char* inner, const char* srd, Bytes& s2, Bytes& v2) {
            std::string scv = scene; scv.replace(scv.rfind("_m.pak"), 6, "_v.pak");
            std::string inv = inner; const size_t k = inv.rfind("_m.p"); if (k != std::string::npos) inv.replace(k, 4, "_v.p");
            Bytes sm, svb, im, iv;
            if (jpart::cpk_get(io, p, scene, sm) && jpart::cpk_get(io, p, scv, svb) && jpart::stpk_get(sm, inner, im) && jpart::stpk_get(svb, inv, iv) &&
                jpart::stpk_get(im, srd, s2) && jpart::stpk_get(iv, std::string(srd) + "v", v2)) return true;
            log.push_back(std::string(srd) + " (5e): not found"); return false;
        };
        Bytes s2, v2;
        if (deep5e("progress/battle100/progress_scene_battle100_route_US_m.pak", "battle100_details_US_m.pak", "vr_detail_US.srd", s2, v2)) {
            for (int i = 0; i < 3; i++) w.chip[i] = srd_image16(s2, v2, "vr_challenge_pl_00" + std::to_string(i) + ".png");
            w.mark = srd_image16(s2, v2, "vr_rule_base.png"); w.check = srd_image16(s2, v2, "vr_rule_check.png");
            w.cleared = srd_image16(s2, v2, "vr_cleared_waku_000.png");
        }
        if (deep5e("progress/online/battle/progress_scene_online_battle_US_m.pak", "online_room_US_m.pak", "online_room_US.srd", s2, v2)) {
            w.frame = srd_image16(s2, v2, "pl_chara_l_000.png"); w.frame_mask = srd_image16(s2, v2, "pl_chara_l_mask_000.png");
        }
        if (jpart::stpk_get(m, "character_select_waku_US_m.pak", pm) && jpart::stpk_get(v, "character_select_waku_US_v.pak", pv) &&
            jpart::stpk_get(pm, "characterselect_waku_US.srd", s) && jpart::stpk_get(pv, "characterselect_waku_US.srdv", sv))
            w.name_pl = srd_image16(s, sv, "waku_name_000.png");
    }
    return e;
}
// The game's strings the menu shows, beyond the ones jsp_pick_art.h reads (V_Pause and I_Button, US). Same message tables as load_art.
inline void load_words(jmods::Io& io, std::map<std::string, std::string>& out, std::vector<std::string>& log)
{
    const jmods::Archive b = jmods::load_archive(io, "partition_op_battle_ps3.cpk");
    Bytes um, pu, pm;
    if (!b.rows.empty() && jpart::cpk_get(io, b, "battle/resident/battle_resident_US_m.pak", um) && jpart::stpk_get(um, "pause_menu_US_m.pak", pu) &&
        jpart::stpk_get(pu, "V_Pause_US.pak", pm))
        jpart::read_words(pm, { "PAU_000", "PAU_003", "PAU_009", "PAU_010" }, out);   // Close menu, Skill table, Re-select character(s), Return to main menu
    else log.push_back("V_Pause_US: not read");
    const jmods::Archive g = jmods::load_archive(io, "partition_op_game_ps3.cpk");
    Bytes gm, sf, mp;
    if (!g.rows.empty() && jpart::cpk_get(io, g, "game/resident/game_resident_US_m.pak", gm) && jpart::stpk_get(gm, "game_system_font_US_m.pak", sf) &&
        jpart::stpk_get(sf, "I_Button_US.pak", mp))
        jpart::read_words(mp, { "BUT_000", "BUT_013", "BUT_045" }, out);              // Confirm, Back, Switch
    else log.push_back("I_Button_US: not read");
}

// Everything the menu draws with. usable(): every piece is there (else the caller keeps the game's own pause menu).
struct Set {
    const jpart::Art* art = nullptr;
    Extra extra;
    std::map<std::string, std::string> words;
    // STYLE A (lane menu-a): the Main Menu's screen parts and the cut-out faces. Optional: without the frame the menu keeps the two-window
    // look above; without a face a row is written in SpFt (never blank).
    const jpart::MenuA* menu = nullptr;
    const jlface::Faces* faces = nullptr;
    bool style_a() const { return menu && menu->frame_ok() && faces && usable(); }
    bool usable() const
    {
        return art && art->panel_ok() && art->cursor.ok() && art->cursorline.ok() && art->rule.ok() && art->band.ok() && art->guide_ok() && art->pad_ok() &&
               art->font.ok() && extra.stars_ok() && extra.arrows_ok();
    }
    std::string word(const char* id, const char* dflt) const
    {
        const auto it = words.find(id);
        if (it != words.end() && !it->second.empty()) return it->second;
        return art ? art->word(id, dflt) : std::string(dflt);
    }
};

// ---- the menu model (what feat_training_menu.cpp shows; pure so the host test can walk it) -------------------------------------------------
enum Kind { K_ONOFF, K_STARS, K_BEHAVIOR, K_ACTION, K_GHOST };   // K_GHOST: a row of the Ghost category (its text and change come from the GT0 hooks)
enum Val { V_STARS, V_BEHAVIOR, V_STAMINA, V_COOLDOWN, V_BURST, V_FREECAM, V_GROUPCAM, V_HIDEHUD, V_RESET_START, V_RESET_CLOSE, V_CALL, V_SAVE,
           V_RESET_SAVED, V_GHOST0 = 100 };   // V_GHOST0 + i: Ghost row i
struct Opt { std::string label; int kind; int id; std::string help; };
struct Cat { std::string name; int game_row; std::string about; std::vector<Opt> opts; };   // game_row: the game's own pause row it does (0 = ours)
struct Flags {
    bool opts = true;        // feat_training_opts.cpp is on (TRAIN_OPTS)
    bool groupcam = false;   // the build has the Group Camera
    int ghost_rows = 0;      // GHOST EXTENSION POINT: rows of the Ghost category (0 = no category)
    std::vector<std::string> ghost_labels, ghost_help;   // their labels and help lines (ghost_rows of each)
    // GT0 (feat_ghost_training.cpp): the ghost rows may come in more than one category (ghost_cat[i], index into ghost_cat_names; empty =
    // all in "Ghost"), and a ghost match (ghost_match) is a standard match: the practice categories (CPU Settings, System Settings,
    // Position Reset, Free Camera) are not shown and the game's Restart row is.
    std::vector<int> ghost_cat;
    std::vector<std::string> ghost_cat_names;
    bool ghost_match = false;
};
// The categories, the same rows and order as before the re-skin; the game's rows carry the game's own names when `S` has them.
inline std::vector<Cat> build_model(const Flags& f, const Set* S = nullptr)
{
    auto w = [S](const char* id, const char* d) { return S ? S->word(id, d) : std::string(d); };
    std::vector<Cat> v;
    if (f.opts && !f.ghost_match) v.push_back({ "CPU Settings", 0, "", {
        { "CPU Level", K_STARS, V_STARS, f.ghost_rows > 0 ? "0 stars: a training dummy. 1 to 5 stars: the CPU fights. Right past 5 stars on Character Select: Ghost."
                                                         : "0 stars: a training dummy. 1 to 5 stars: the CPU fights at that level." },
        { "CPU Behavior", K_BEHAVIOR, V_BEHAVIOR, "What the dummy does at 0 stars." } } });
    if (f.ghost_rows > 0) {   // GHOST EXTENSION POINT (GT0): the Ghost categories, right after the CPU's (first in a ghost match)
        const size_t nc = f.ghost_cat_names.empty() ? 1 : f.ghost_cat_names.size();
        for (size_t c = 0; c < nc; c++) {
            Cat g{ f.ghost_cat_names.empty() ? std::string("Ghost") : f.ghost_cat_names[c], 0, "", {} };
            for (int i = 0; i < f.ghost_rows; i++) {
                const size_t ci = i < int(f.ghost_cat.size()) ? size_t(f.ghost_cat[size_t(i)]) : 0;
                if (ci != c) continue;
                g.opts.push_back({ i < int(f.ghost_labels.size()) ? f.ghost_labels[size_t(i)] : std::string("Ghost"), K_GHOST, V_GHOST0 + i,
                                   i < int(f.ghost_help.size()) ? f.ghost_help[size_t(i)] : std::string() });
            }
            if (!g.opts.empty()) v.push_back(g);
        }
    }
    if (f.ghost_match) {   // GT0: a standard match: no practice settings; Hide HUD stays (pictures); the game's Restart is back
        Cat cam{ "Camera / HUD", 0, "", { { "Hide HUD", K_ONOFF, V_HIDEHUD, "No bars, portraits or map (for pictures)." } } };
        v.push_back(cam);
        v.push_back({ w("PAU_003", "Skill table"), 2, "The fighter's moves and how to do them.", {} });
        v.push_back({ "Restart", 3, "The match again from the start, against the same ghost.", {} });
        v.push_back({ w("PAU_009", "Re-select character(s)"), 4, "Back to Character Select.", {} });
        v.push_back({ w("PAU_010", "Return to main menu"), 5, "Leave Training Mode.", {} });
        return v;
    }
    Cat sys{ "System Settings", 0, "", { { "Unlimited Stamina", K_ONOFF, V_STAMINA, "Stamina is not used up." } } };
    if (f.opts) { sys.opts.push_back({ "Infinite Support", K_ONOFF, V_COOLDOWN, "On: a Support can be called again as soon as it has left." });   // FIX (test15 report): was "Support Cooldown" with Off = no cooldown, read as "infinite support off"
                  sys.opts.push_back({ "Infinite Victory Burst", K_ONOFF, V_BURST, "The Victory gauge stays full and a burst does not run out." }); }
    v.push_back(sys);
    if (f.opts) v.push_back({ "Position Reset", 0, "", {
        { "Reset to Start Positions", K_ACTION, V_RESET_START, "Everyone back to where the fight began. In the fight: Select + Cross." },
        { "Reset Close Together", K_ACTION, V_RESET_CLOSE, "The opponent right in front of Player 1. In the fight: Select + Circle." },
        { "Move CPU to Player", K_ACTION, V_CALL, "Brings the opponent to Player 1. In the fight: Select + Triangle." },
        { "Save Positions", K_ACTION, V_SAVE, "Remembers where everyone stands now. In the fight: Select + R1." },
        { "Reset to Saved Positions", K_ACTION, V_RESET_SAVED, "Everyone back to the saved positions. In the fight: Select + Square." } } });
    Cat cam{ "Camera / HUD", 0, "", { { "Free Camera", K_ONOFF, V_FREECAM, "Fly the camera with the sticks; the fighters stand still." } } };
    if (f.groupcam) cam.opts.push_back({ "Group Camera", K_ONOFF, V_GROUPCAM, "One camera that keeps every fighter in view." });
    cam.opts.push_back({ "Hide HUD", K_ONOFF, V_HIDEHUD, "No bars, portraits or map (for pictures)." });
    v.push_back(cam);
    v.push_back({ w("PAU_003", "Skill table"), 2, "The fighter's moves and how to do them.", {} });
    v.push_back({ w("PAU_009", "Re-select character(s)"), 4, "Back to Character Select.", {} });
    v.push_back({ w("PAU_010", "Return to main menu"), 5, "Leave Training Mode.", {} });
    return v;
}

// ---- the view (what one paint shows) ------------------------------------------------------------------------------------------------------
struct Row { std::string label, value; int kind = K_ONOFF; int stars = 0; bool locked = false, dim_value = false, noarrows = false; };   // noarrows: a read-only value (GT0 info rows)
struct View {
    std::string ltitle = "Training Menu";
    std::vector<std::string> cats; std::vector<int> cat_game;   // cat_game[i]: 1 = one of the game's own rows (a little apart, below)
    int cat = 0, focus = 0;                                     // focus 0: the left window, 1: the right
    std::string rtitle; std::vector<Row> rows; int sel = 0, scroll = 0;
    std::string about;                                          // a category with no rows (one of the game's): its line
    std::string help;                                           // the help line of the selected row (focus 1)
    int extra_keys = 0;                                         // CREATIVE CONTROL: a ghost row's extra buttons (1 Square, 2 Triangle, 4 Select): the Workshop's guide strip
    int comic = 0;                                              // STYLE A: the comic strips' colour (0 red: Training, 5 purple: Ghost)
    std::string gold;                                           // STYLE A: the screen title in the gold face ("" = the game's "Pause Menu" plate)
    std::string tags;                                           // STYLE A: the ghost's style tags (GT1), right of the panel header
    std::string key_back() const { return std::to_string(comic) + "|" + gold; }
    std::vector<jpskin::Guide> guide;
    std::string key_left() const
    {
        std::string k = ltitle + '\x1f' + std::to_string(cat) + '\x1f' + std::to_string(focus);
        for (size_t i = 0; i < cats.size(); i++) k += '\x1e' + cats[i] + (i < cat_game.size() && cat_game[i] ? "*" : "");
        return k;
    }
    std::string key_right() const
    {
        std::string k = tags + "|" + rtitle + '\x1f' + std::to_string(focus) + '\x1f' + std::to_string(sel) + '\x1f' + std::to_string(scroll) + '\x1f' + about + '\x1f' + help;
        for (const Row& r : rows) k += '\x1e' + r.label + '\x1d' + r.value + '\x1d' + std::to_string(r.kind) + ',' + std::to_string(r.stars) + (r.locked ? "L" : "") + (r.dim_value ? "D" : "") + (r.noarrows ? "N" : "");
        return k;
    }
    std::string key_guide() const
    {
        std::string k;
        for (const jpskin::Guide& g : guide) k += std::to_string(g.glyph) + ',' + std::to_string(g.glyph2) + g.s + '\x1f';
        return k + std::to_string(extra_keys);
    }
};

// FIX (gt0 run g4, 2026-11-29): on a loaded PC the game's pause info reads "no pause" for a moment after almost every press, longer than the
// blink tolerance; the windows dropped and came back with the focus reset to the left window, so the next presses moved categories. When
// the windows come back soon after the list was lost WITHOUT the menu asking the game for a row (a blink, not a close or one of the game's
// own screens), the focus window is kept (the category, row and scroll are globals that a re-show never reset).
struct Resume {
    unsigned long long until = 0; int focus = 0;
    // the windows went because the pause list was not up; asked: the menu had asked the game for one of its rows (a real leave)
    void lost(unsigned long long now, bool asked, int cur_focus, unsigned long long keep_ms) { if (asked) { until = 0; return; } until = now + keep_ms; focus = cur_focus; }
    // the focus window to show with: the kept one within the keep time, else the left window
    int show(unsigned long long now) { const int f = now < until ? focus : 0; until = 0; return f; }
};

// FIX (gt0 run g15): after a match's Results the game shows its after-match list (its row 3 is View Replay, not Restart) on the same pause
// object as its pause list, so the skin drew its PAUSE labels over it. The same test as gt0's post_match (a counted end and no fight HUD):
// a round decided (the result word, jsp_fight_end_state > 0) marks it, a round running again (the fight HUD up, no result) clears it; the
// list is the after-match one while marked and no fight HUD is up. Then the list is the game's own (no windows, the pad is the game's).
struct AfterMatch {
    bool decided = false;
    // end: jsp_fight_end_state (-1 unknown, 0 running, 1-3 decided); fight: the fight HUD is up (jsp_tr_fight)
    void tick(int end, bool fight) { if (end > 0) decided = true; else if (end == 0 && fight) decided = false; }
    bool list(bool fight) const { return decided && !fight; }
};

// Is this HUD draw (box x0, y0, x1, y1 in -1..1, y up) part of the game's pause panel under the menu? 1: wholly inside the panel's place
// (720p x 432..848, y 192..528); 2 (wide): a thin draw (under 72 px high; the in-game log: the strip is two 64 px draws reaching y 551, under 1000 px wide) whose centre is inside it (its quad reaches
// out: the dark strip at y ~490 of the art review); 0: drawn.
inline int pause_hide(const float* box, bool wide)
{
    if (box[0] >= -0.36f && box[2] <= 0.36f && box[1] >= -0.52f && box[3] <= 0.52f) return 1;
    if (!wide) return 0;
    const float cx = (box[0] + box[2]) * 0.5f, cy = (box[1] + box[3]) * 0.5f, hh = box[3] - box[1], ww = box[2] - box[0];
    return cx >= -0.36f && cx <= 0.36f && cy >= -0.52f && cy <= 0.52f && hh < 72.0f / 360.0f && ww < 1000.0f / 640.0f ? 2 : 0;
}

// ---- layout (1280 x 720 layout space; the overlay stretches it) -----------------------------------------------------------------------------
constexpr int kLX = 130, kLW = 360, kRX = 502, kRW = 648, kWY = 92, kWH = 520;
constexpr int kRowY = 74, kRowH = 46, kBandH = 40, kGameGap = 22;   // first row's top, row pitch, band height, the gap before the game's rows
constexpr int kRightRows = 7;                                        // rows the right window shows (it scrolls)
constexpr float kTitleSc = 1.0f, kRowSc = 0.86f, kHelpSc = 0.68f;
constexpr int kGuideY = 638;                                         // the guide strip (the game's menus have theirs at the foot)
inline int row_top(const View& v, int i)   // left window: the top of category row i (window coordinates)
{
    const bool gap = i < int(v.cat_game.size()) && v.cat_game[size_t(i)];
    return kRowY + i * kRowH + (gap ? kGameGap : 0);
}

// Word wrap at `w` pixels (at most `maxl` lines; the last one cut with "...").
inline std::vector<std::string> wrap(const jpskin::Painter& P, const std::string& s, float w, float sc, int maxl)
{
    std::vector<std::string> out; std::string line, word;
    auto flush_word = [&]() {
        if (word.empty()) return;
        const std::string t = line.empty() ? word : line + " " + word;
        if (P.tw(t, sc) <= w || line.empty()) line = t; else { out.push_back(line); line = word; }
        word.clear();
    };
    for (char c : s) { if (c == ' ') flush_word(); else word += c; }
    flush_word();
    if (!line.empty()) out.push_back(line);
    if (int(out.size()) > maxl) { out.resize(size_t(maxl)); out.back() = P.fit(out.back() + " ...", w, sc); }
    for (std::string& l : out) l = P.fit(l, w, sc);
    return out;
}

// The pause panel 9-slice with a tint (dimmed for the window that is not in use: the game's panel darkened, not a drawn veil).
inline void panel(Canvas& c, const jpart::Art& a, float x, float y, float W, float H, float k, float tint)
{
    const Image* p = a.pl;
    const float xs[3] = { x, x + k, x + W - k }, ws[3] = { k, W - 2 * k, k }, ys[3] = { y, y + k, y + H - k }, hs[3] = { k, H - 2 * k, k };
    for (int r = 0; r < 3; r++) for (int q = 0; q < 3; q++) {
        const Image& im = p[r * 3 + q];
        c.image(im, 0, 0, float(im.w), float(im.h), xs[q], ys[r], ws[q], hs[r], 1.0f, jpskin::OVER, tint, tint, tint);
    }
}
// text in SpFt (x, baseline); tone as jsp_pick_skin.h (WHITE, GREY, AMBER, DIM); `dim` darkens it for the window not in use
inline void say(Canvas& c, const jpart::Art& a, float x, float base, const std::string& s, float sc, int tone, bool dim)
{
    uint8_t r = 255, g = 255, b = 255; float al = 1.0f;
    if (tone == jpskin::GREY) r = g = b = 190; else if (tone == jpskin::AMBER) { r = 255; g = 204; b = 40; }
    else if (tone == jpskin::DIM) { r = g = b = 150; }
    if (dim) al = 0.55f;
    c.text(a.font, x, base, s, sc, r, g, b, al);
}
inline void say_c(Canvas& c, const jpart::Art& a, const jpskin::Painter& P, float cx, float base, const std::string& s, float sc, int tone, bool dim)
{
    say(c, a, cx - P.tw(s, sc) * 0.5f, base, s, sc, tone, dim);
}
inline void cursor(Canvas& c, const jpart::Art& a, float x, float y, float W, float H, float al)
{
    c.image(a.cursor, 0, 1, float(a.cursor.w), 41, x, y, W, H, al, jpskin::GLOW);
    c.image(a.cursorline, 0, 0, float(a.cursorline.w), 26, x, y + H - 13, W, 26, al, jpskin::GLOW);
}
inline void band(Canvas& c, const jpart::Art& a, float x, float y, float W, float H, float al)
{
    c.image(a.band, 0, 0, float(a.band.w), 50, x, y, W, H, 0.55f * al);
}
// the five COM-level stars, `n` lit, centred on cx; h = the row's height
inline void stars(Canvas& c, const Extra& e, float cx, float cy, float h, int n, float al)
{
    const float k = h / float(e.star_row.h), w = e.star_row.w * k, x0 = cx - w * 0.5f, y0 = cy - h * 0.5f;
    c.image(e.star_row, x0, y0, w, h, al);
    const float s = e.star_on.h * k * 1.04f;   // the lit star is a little larger than its slot, as on Character Select
    for (int i = 0; i < 5 && i < n; i++) c.image(e.star_on, x0 + e.slot[size_t(i)] * k - s * 0.5f, cy - s * 0.5f, s, s, al);
}

struct Pic { int x = 0, y = 0, w = 0, h = 0; std::vector<uint8_t> px; };   // straight RGBA at (x, y) in layout space
inline Pic finish(const Canvas& c, int x, int y) { Pic p; p.x = x; p.y = y; p.w = c.w; p.h = c.h; c.straight(p.px); return p; }

// The left window: the categories.
inline Pic paint_left(const Set& S, const View& v)
{
    const jpart::Art& a = *S.art; const jpskin::Painter P(S.art, nullptr);
    const bool dim = v.focus != 0;
    Canvas c; c.make(kLW, kWH);
    panel(c, a, 0, 0, kLW, kWH, 64, dim ? 0.55f : 1.0f);
    say(c, a, 26, 40, P.fit(v.ltitle, kLW - 52.0f, kTitleSc), kTitleSc, jpskin::WHITE, dim);
    c.image(a.rule, 24, 54, kLW - 48.0f, 8, dim ? 0.5f : 1.0f);
    for (int i = 0; i < int(v.cats.size()); i++) {
        const float y = float(row_top(v, i));
        band(c, a, 18, y, kLW - 36.0f, kBandH, dim ? 0.5f : 1.0f);
        if (i == v.cat) cursor(c, a, 18, y, kLW - 36.0f, kBandH, dim ? 0.45f : 1.0f);
        say_c(c, a, P, kLW * 0.5f, y + 29, P.fit(v.cats[size_t(i)], kLW - 60.0f, kRowSc), kRowSc, i == v.cat ? jpskin::WHITE : jpskin::GREY, dim);
    }
    return finish(c, kLX, kWY);
}
// The right window: the selected category's rows (or the line of one of the game's rows), the help line.
inline Pic paint_right(const Set& S, const View& v)
{
    const jpart::Art& a = *S.art; const Extra& e = S.extra; const jpskin::Painter P(S.art, nullptr);
    const bool dim = v.focus != 1;
    Canvas c; c.make(kRW, kWH);
    panel(c, a, 0, 0, kRW, kWH, 64, dim ? 0.55f : 1.0f);
    say(c, a, 26, 40, P.fit(v.rtitle, kRW - 52.0f, kTitleSc), kTitleSc, jpskin::WHITE, dim);
    c.image(a.rule, 24, 54, kRW - 48.0f, 8, dim ? 0.5f : 1.0f);
    if (v.rows.empty()) {
        int k = 0;
        for (const std::string& l : wrap(P, v.about, kRW - 80.0f, 0.78f, 3)) say_c(c, a, P, kRW * 0.5f, 190.0f + 32.0f * k++, l, 0.78f, jpskin::WHITE, dim);
        // the game's way to say "press Cross": its button glyph and its word
        const std::string cw = S.word("BUT_000", "Confirm");
        const float gw = 30, tw = P.tw(cw, 0.78f), x0 = kRW * 0.5f - (gw + 8 + tw) * 0.5f, by = 190.0f + 32.0f * k + 40.0f;
        c.image(a.pad[jpart::PG_CROSS], x0, by - 24, gw, gw, dim ? 0.55f : 1.0f);
        say(c, a, x0 + gw + 8, by, cw, 0.78f, jpskin::GREY, dim);
        return finish(c, kRX, kWY);
    }
    const float vcx = kRW - 150.0f;   // the middle of the value column
    const int n = int(v.rows.size());
    for (int k = 0; k < kRightRows && v.scroll + k < n; k++) {
        const int i = v.scroll + k; const Row& r = v.rows[size_t(i)];
        const float y = float(kRowY + k * kRowH);
        const bool on = !dim && i == v.sel;
        band(c, a, 18, y, kRW - 36.0f, kBandH, dim ? 0.5f : 1.0f);
        if (on) cursor(c, a, 18, y, kRW - 36.0f, kBandH, 1.0f);
        say(c, a, 40, y + 29, P.fit(r.label, vcx - 120.0f - 40.0f, kRowSc), kRowSc, on ? jpskin::WHITE : jpskin::GREY, dim);
        float vw = 0;
        if (r.kind == K_STARS) {
            vw = e.star_row.w * (30.0f / e.star_row.h);
            stars(c, e, vcx, y + kBandH * 0.5f, 30, r.stars, dim ? 0.55f : 1.0f);
        } else if (r.kind == K_ACTION) {
            if (on && !r.dim_value) {   // Cross + the game's "Confirm"
                const std::string cw = r.value.empty() ? S.word("BUT_000", "Confirm") : r.value;
                const float gw = 28, tw = P.tw(cw, kRowSc), x0 = vcx - (gw + 6 + tw) * 0.5f;
                c.image(a.pad[jpart::PG_CROSS], x0, y + 6, gw, gw, 1.0f);
                say(c, a, x0 + gw + 6, y + 29, cw, kRowSc, jpskin::WHITE, false);
            } else if (r.dim_value) say_c(c, a, P, vcx, y + 29, r.value, kRowSc, on ? jpskin::GREY : jpskin::DIM, dim);
            continue;
        } else {
            vw = P.tw(r.value, kRowSc);
            say_c(c, a, P, vcx, y + 29, r.value, kRowSc, r.locked ? jpskin::DIM : (on ? jpskin::WHITE : jpskin::GREY), dim);
        }
        if (on && !r.locked && !r.noarrows) {   // the game's value arrows either side (Character Select's)
            const float ah = 21, aw = e.arrow_r.w * (ah / e.arrow_r.h), gap = 14, half = std::max(vw * 0.5f, 40.0f);
            c.image(e.arrow_l, vcx - half - gap - aw, y + (kBandH - ah) * 0.5f, aw, ah, 1.0f);
            c.image(e.arrow_r, vcx + half + gap, y + (kBandH - ah) * 0.5f, aw, ah, 1.0f);
        }
    }
    // more rows above / below: the same arrow turned
    const float ax = kRW - 40.0f, aw = 21, ah = e.arrow_up.h * (aw / e.arrow_up.w);
    if (v.scroll > 0) c.image(e.arrow_up, ax, kRowY - ah - 2, aw, ah, dim ? 0.5f : 1.0f);
    if (v.scroll + kRightRows < n) c.image(e.arrow_dn, ax, kRowY + kRightRows * kRowH - 4.0f, aw, ah, dim ? 0.5f : 1.0f);
    if (!dim && !v.help.empty()) {   // the help line, under the game's header rule (mirrored at the foot)
        const float hy = kRowY + kRightRows * kRowH + 14.0f;
        c.image(a.rule, 24, hy, kRW - 48.0f, 8, 0.8f);
        int k = 0;
        for (const std::string& l : wrap(P, v.help, kRW - 64.0f, kHelpSc, 2)) say(c, a, 32, hy + 36.0f + 26.0f * k++, l, kHelpSc, jpskin::WHITE, false);
    }
    return finish(c, kRX, kWY);
}
// The guide strip (the game's own, with its glyphs and words), centred under the windows.
inline Pic paint_guide(const Set& S, const View& v)
{
    const jpskin::Painter P(S.art, nullptr);
    const float w = P.guide(nullptr, 0, 0, 0, 0, v.guide, 1.0f, nullptr);
    Canvas c; c.make(int(w), 39);
    std::vector<jpskin::TextOp> none;   // never filled: the font is there (usable())
    P.guide(&c, 0, 0, 0, 0, v.guide, 1.0f, &none);
    return finish(c, int((kLX + kRX + kRW) * 0.5f - w * 0.5f), S.style_a() ? 662 : kGuideY);
}

// ---- STYLE A (lane menu-a; the owner 2026-11-29 picked "Style A": the Battle Modes look) --------------------------------------------------
// The pause becomes a J-Stars menu screen over the frozen fight, built like the Main Menu / Battle Modes page, from the game's own parts:
//   comic strips top and bottom (red for Training, purple for Ghost), the dark diagonal title slab top left with the game's "Pause Menu"
//   plate (or a gold title), the categories as the Main Menu's cascading list in the chrome face (each row a little further right), the
//   selected one on the gold sweep with the flame and the selected (black) look, the pause panel on the right with its corner deco and a
//   chrome header, a full-width help bar with thin gold lines, and the guide strip at the foot. Row words and values stay SpFt (as the game).
// Pictures (each painted only when what it shows changes, then blitted): the back (strips + slab + title), the list, the panel, the help bar
// and the guide strip.
constexpr int kAListX = 70, kAListY = 172, kAPitch = 44, kAStep = 9, kAGameGap = 14;   // the cascade
constexpr int kAPX = 600, kAPY = 160, kAPW = 610, kAPH = 390;                        // the right panel
constexpr int kARowY = 78, kARowPitch = 46, kARows = 6;                               // its rows (panel coordinates)
constexpr int kAHelpY = 560, kAHelpH = 72, kAGuideY = 662;
constexpr float kAOffCap = 23, kAOnCap = 27, kAHeadCap = 26, kATitleCap = 40;
inline int right_rows(const Set& S) { return S.style_a() ? kARows : kRightRows; }
// a value that ends in a share ("Dash in 46%", "12%"): the share, else -1
inline int share_pct(const std::string& v)
{
    if (v.size() < 2 || v.back() != '%') return -1;
    size_t i = v.size() - 1; int n = 0, k = 1, d = 0;
    while (i > 0 && v[i - 1] >= '0' && v[i - 1] <= '9' && d < 3) { n += (v[i - 1] - '0') * k; k *= 10; i--; d++; }
    return d ? std::min(n, 100) : -1;
}

// a line in a cut-out face at (x, base line) with capital height `cap`, fitted into maxw; SpFt when the face is not there (never blank)
inline void face_say(Canvas& c, const Set& S, const jlface::Face* f, float x, float base, const std::string& s, float cap, float maxw, float al, bool dark)
{
    // set lines are kept (a cursor move re-composites, it does not set the words again): keyed by face, text, size and width
    static thread_local std::map<std::string, jlface::Label> memo;
    jlface::Label L;
    if (f) {
        const std::string k = std::to_string(reinterpret_cast<uintptr_t>(f)) + "|" + std::to_string(int(cap * 4)) + "|" + std::to_string(int(maxw)) + "|" + s;
        const auto it = memo.find(k);
        if (it != memo.end()) L = it->second;
        else { L = jlface::render_fit(*f, s, cap, maxw); if (memo.size() > 96) memo.clear(); memo[k] = L; }
    }
    if (L.ok()) { c.image(L.img, x - L.left, base - L.base, float(L.img.w), float(L.img.h), al); return; }
    const jpart::Font& F = S.art->font; const jpskin::Painter P(S.art, nullptr);
    float sc = F.cap > 0 ? cap / float(F.cap) : 1.0f;
    if (P.tw(s, sc) > maxw && maxw > 0) sc *= maxw / P.tw(s, sc);
    const uint8_t v = dark ? 20 : 255;
    c.text(F, x, base, s, sc, v, v, v, al);
}
// SpFt with the game's soft dark drop (the help bar's text)
inline void say_shadow(Canvas& c, const jpart::Art& a, float x, float base, const std::string& s, float sc)
{
    for (int dy = 1; dy <= 3; dy++) c.text(a.font, x + 1, base + float(dy), s, sc, 0, 0, 0, 0.35f);
    c.text(a.font, x, base, s, sc, 255, 255, 255, 1.0f);
}
// The back: comic strips, the title slab and the title. Three pictures (top strip with slab and title, bottom strip).
inline std::vector<Pic> paint_back_a(const Set& S, const View& v)
{
    const jpart::MenuA& m = *S.menu; const jpart::Art& a = *S.art;
    const int ci = std::clamp(v.comic, 0, 6);
    const jpart::Image& up = m.comic_up[ci].ok() ? m.comic_up[ci] : m.comic_up[0];
    const jpart::Image& dn = m.comic_dn[ci].ok() ? m.comic_dn[ci] : m.comic_dn[0];
    std::vector<Pic> out;
    {   // top: y 0..150 (strip at -6, slab at 52)
        Canvas c; c.make(1280, 150);
        c.image(up, 0, -6, 1280, float(up.h), 1.0f);
        c.image(m.title_bar, -40, 52, 760, 92, 1.0f);
        if (!v.gold.empty() && S.faces) face_say(c, S, &S.faces->gold, 70, 112, v.gold, kATitleCap, 560, 1.0f, false);
        else if (a.title_plate.ok()) c.image(a.title_plate, 70, 66, a.title_plate.w * (56.0f / a.title_plate.h), 56, 1.0f);
        else face_say(c, S, &S.faces->gold, 70, 112, "Pause Menu", kATitleCap, 560, 1.0f, false);
        out.push_back(finish(c, 0, 0));
    }
    {   Canvas c; c.make(1280, 58); c.image(dn, 0, 0, 1280, float(dn.h), 1.0f); out.push_back(finish(c, 0, 720 - 58)); }   // its foot below the screen is cut
    return out;
}
// the list's row tops (screen y) and pitch: the Main Menu's 44 px, closer when the list is long
inline float a_pitch(const View& v) { const int n = std::max<int>(1, int(v.cats.size())); return std::min(float(kAPitch), (kAHelpY - 16.0f - kAListY - kAGameGap) / n); }
inline float a_row_y(const View& v, int i)
{
    bool gap = false; for (int k = 0; k <= i && k < int(v.cat_game.size()); k++) gap = gap || v.cat_game[size_t(k)];
    return kAListY + i * a_pitch(v) + (gap ? kAGameGap : 0);
}
// The list: the categories as the Main Menu's cascade. One picture, x 0..640, y 150..560.
inline Pic paint_list_a(const Set& S, const View& v)
{
    const jpart::MenuA& m = *S.menu;
    const int X0 = 0, Y0 = 150;
    Canvas c; c.make(640, kAHelpY - Y0);
    const float al = v.focus != 0 ? 0.55f : 1.0f;
    for (int i = 0; i < int(v.cats.size()); i++) {
        const float y = a_row_y(v, i) - Y0, x = float(kAListX + i * kAStep - X0);
        const float maxw = 600.0f - x;
        if (i == v.cat) {
            c.image(m.sweep, x - 40, y - 2, 560, 44, v.focus != 0 ? 0.6f : 1.0f);
            if (m.fire.ok()) c.image(m.fire, x - 70, y - 16, 120, 72, al, jpskin::GLOW);
            face_say(c, S, &S.faces->on, x + 18, y + 33, v.cats[size_t(i)], kAOnCap, maxw, 1.0f, true);
        } else face_say(c, S, &S.faces->off, x + 18, y + 33, v.cats[size_t(i)], kAOffCap, maxw, al, false);
    }
    return finish(c, X0, Y0);
}
// The right panel: the pause panel, its corner deco, a chrome header, the rows (bands, cursor sweep, SpFt words and values, arrows, stars).
inline Pic paint_panel_a(const Set& S, const View& v)
{
    const jpart::Art& a = *S.art; const jpart::MenuA& m = *S.menu; const Extra& e = S.extra; const jpskin::Painter P(S.art, nullptr);
    const bool dim = v.focus != 1;
    const float W = kAPW, H = kAPH;
    // the part that does not move with the cursor (panel, deco, header, tags, rule, the row bands) is kept and copied (review M2: a cursor
    // move re-composites only the rows)
    const int nb = v.rows.empty() ? 0 : std::min(kARows, int(v.rows.size()) - v.scroll);
    static thread_local std::string bkey; static thread_local Canvas base;
    const std::string key = std::to_string(reinterpret_cast<uintptr_t>(&S)) + "|" + std::to_string(reinterpret_cast<uintptr_t>(S.faces)) + "|" + (dim ? "d" : "f") + "|" +
                            std::to_string(nb);
    if (key != bkey) {
        base.make(kAPW, kAPH);
        panel(base, a, 0, 0, W, H, 48, dim ? 0.7f : 1.0f);
        if (m.deco.ok()) base.image(m.deco, W - 70, 4, 64, 64, 0.8f);
        base.image(a.rule, 22, 58, W - 44, 8, dim ? 0.6f : 1.0f);
        for (int k = 0; k < nb; k++) band(base, a, 18, float(kARowY + k * kARowPitch), W - 36, kBandH, dim ? 0.5f : 1.0f);
        bkey = key;
    }
    Canvas c = base;
    const float tw_ = v.tags.empty() ? 0.0f : std::min(260.0f, P.tw(v.tags, 0.62f));
    face_say(c, S, &S.faces->off, 30, 48, v.rtitle, kAHeadCap, W - 120 - (tw_ > 0 ? tw_ + 20 : 0), dim ? 0.75f : 1.0f, false);
    if (tw_ > 0) say(c, a, W - 84 - tw_, 46, P.fit(v.tags, 260.0f, 0.62f), 0.62f, jpskin::AMBER, dim);   // GT1 style tags
    if (v.rows.empty()) {
        int k = 0;
        for (const std::string& l : wrap(P, v.about, W - 80.0f, 0.78f, 3)) say_c(c, a, P, W * 0.5f, 150.0f + 32.0f * k++, l, 0.78f, jpskin::WHITE, dim);
        const std::string cw = S.word("BUT_000", "Confirm");
        const float gw = 30, tw = P.tw(cw, 0.78f), x0 = W * 0.5f - (gw + 8 + tw) * 0.5f, by = 150.0f + 32.0f * k + 40.0f;
        c.image(a.pad[jpart::PG_CROSS], x0, by - 24, gw, gw, dim ? 0.55f : 1.0f);
        say(c, a, x0 + gw + 8, by, cw, 0.78f, jpskin::GREY, dim);
        return finish(c, kAPX, kAPY);
    }
    const bool yaz = m.yaz.ok();
    const float vcx = W - 150.0f;
    const int n = int(v.rows.size());
    for (int k = 0; k < kARows && v.scroll + k < n; k++) {
        const int i = v.scroll + k; const Row& r = v.rows[size_t(i)];
        const float y = float(kARowY + k * kARowPitch);
        const bool on = !dim && i == v.sel;
        if (on) cursor(c, a, 18, y, W - 36, kBandH, 1.0f);
        say(c, a, 40, y + 29, P.fit(r.label, vcx - 120.0f - 40.0f, kRowSc), kRowSc, on ? jpskin::WHITE : jpskin::GREY, dim);
        float vw = 0;
        if (r.kind == K_STARS) { vw = e.star_row.w * (30.0f / e.star_row.h); stars(c, e, vcx, y + kBandH * 0.5f, 30, r.stars, dim ? 0.55f : 1.0f); }
        else if (r.kind == K_ACTION) {
            if (on && !r.dim_value) {
                const std::string cw = r.value.empty() ? S.word("BUT_000", "Confirm") : r.value;
                const float gw = 28, tw = P.tw(cw, kRowSc), x0 = vcx - (gw + 6 + tw) * 0.5f;
                c.image(a.pad[jpart::PG_CROSS], x0, y + 6, gw, gw, 1.0f);
                say(c, a, x0 + gw + 6, y + 29, cw, kRowSc, jpskin::WHITE, false);
            } else if (r.dim_value || !r.value.empty()) say_c(c, a, P, vcx, y + 29, r.value, kRowSc, on ? jpskin::GREY : jpskin::DIM, dim);
            continue;
        } else {
            const std::string val = P.fit(r.value, 230.0f, kRowSc);
            vw = P.tw(val, kRowSc);
            const int pc = share_pct(r.value);
            float base = y + 29;
            if (pc >= 0 && m.grade0.ok() && m.grade1.ok()) {   // a share ("Dash in 46%", "This Match" shares): Options' volume bar under the words
                const float bx = vcx - 115, bw = 230, by = y + 27, bh = 11;
                c.image(m.grade0, bx, by, bw, bh, dim ? 0.55f : 1.0f);
                const float f = std::clamp(pc / 100.0f, 0.0f, 1.0f);
                if (f > 0) c.image(m.grade1, 0, 0, m.grade1.w * f, float(m.grade1.h), bx, by, bw * f, bh, dim ? 0.55f : 1.0f);
                base = y + 23;
            }
            say_c(c, a, P, vcx, base, val, pc >= 0 ? 0.76f : kRowSc, r.locked ? jpskin::DIM : (on ? jpskin::WHITE : jpskin::GREY), dim);
            if (r.locked && m.locked.ok()) c.image(m.locked, vcx - vw * 0.5f - 34, y + 4, 29, 32, dim ? 0.55f : 1.0f);
        }
        if (on && !r.locked && !r.noarrows) {   // Options' value arrows either side
            const float half = std::max(vw * 0.5f, 60.0f), gap = 12;
            if (yaz) {
                const float ah = 28, aw = m.yaz.w * (ah / m.yaz.h);
                c.image(mirror_x(m.yaz), vcx - half - gap - aw, y + (kBandH - ah) * 0.5f, aw, ah, 1.0f);
                c.image(m.yaz, vcx + half + gap, y + (kBandH - ah) * 0.5f, aw, ah, 1.0f);
            } else {
                const float ah = 21, aw = e.arrow_r.w * (ah / e.arrow_r.h);
                c.image(e.arrow_l, vcx - half - gap - aw, y + (kBandH - ah) * 0.5f, aw, ah, 1.0f);
                c.image(e.arrow_r, vcx + half + gap, y + (kBandH - ah) * 0.5f, aw, ah, 1.0f);
            }
        }
    }
    const float ax = W - 44.0f, aw = 21, ah = e.arrow_up.h * (aw / e.arrow_up.w);
    if (v.scroll > 0) c.image(e.arrow_up, ax, kARowY - ah - 2, aw, ah, dim ? 0.5f : 1.0f);
    if (v.scroll + kARows < n) c.image(e.arrow_dn, ax, kARowY + kARows * kARowPitch - 4.0f, aw, ah, dim ? 0.5f : 1.0f);
    return finish(c, kAPX, kAPY);
}
// The help bar across the screen (the Battle Modes help bar: main_pl_000 between two thin gold lines) with the help line in SpFt.
inline Pic paint_help_a(const Set& S, const std::string& help)
{
    const jpart::Art& a = *S.art; const jpart::MenuA& m = *S.menu; const jpskin::Painter P(S.art, nullptr);
    static thread_local std::string bkey; static thread_local Canvas base;   // the bar itself is kept; only the words change
    const std::string key = std::to_string(reinterpret_cast<uintptr_t>(&m));
    if (key != bkey) {
        base.make(1280, kAHelpH + 16);
        base.image(m.help_pl, 0, 8, 1280, kAHelpH, 0.95f);
        base.image(m.gold_line, 0, 2, 1280, 10, 0.9f); base.image(m.gold_line, 0, kAHelpH + 4, 1280, 10, 0.9f);
        bkey = key;
    }
    Canvas c = base;
    if (help.find('\n') != std::string::npos) {   // GT1's one-card explainer: up to three lines
        std::vector<std::string> ls; std::string cur;
        for (char ch : help) { if (ch == '\n') { ls.push_back(cur); cur.clear(); } else cur += ch; }
        ls.push_back(cur);
        for (size_t k = 0; k < ls.size() && k < 3; k++) say_shadow(c, a, 120, 8 + 22.0f + 20.0f * k, P.fit(ls[k], 1100.0f, 0.6f), 0.6f);
    } else if (!help.empty()) {
        const float x = 120, w = 1280 - x - 60;
        if (P.tw(help, 0.86f) <= w) say_shadow(c, a, x, 8 + 46, help, 0.86f);
        else { int k = 0; const std::vector<std::string> ls = wrap(P, help, w, 0.72f, 2);
               for (const std::string& l : ls) say_shadow(c, a, x, 8 + (ls.size() > 1 ? 32.0f : 46.0f) + 28.0f * k++, l, 0.72f); }
    }
    return finish(c, 0, kAHelpY - 8);
}

// ======================================================================================================================================
// ---- GHOST WORKSHOP (ghost creative control, lane 5; GHOST_CREATIVE_CONTROL_DESIGN.md 10, 10A) ------------------------------------
// OWNERSHIP: this block (down to "END GHOST WORKSHOP") is the painter helper lane's (feat/ghost-cc-L5b). The structs are the contract with
// feat_training_menu.cpp (lane 5), which fills WsView from jgw::Model (jsp_ghost_ui.h) + jgt::Panel and runs the motion (the owner
// 2026-11-30: "Keep full polish"): it blits the pictures these functions return each frame of an animation at moved positions or cut
// widths. The overlay has no alpha or scale, so fades are pre-made alpha copies (WsSprites) and growth is a cut width. Every picture is the
// game's own art (Set.art, Set.menu, Set.extra) and SpFt words: no drawn shapes, no Fira. A piece the disc did not give: an empty Pic (the
// caller then draws nothing there). Layout: 1280 x 720 layout space, as the Training menu. Pic x / y = where it goes on the screen
// (sprites: 0, 0; the caller places them with WsGeom).
// The motion the caller does with these (design 10A.2): strips slide in (8 frames), the card slides from the left (6), the meter fills
// (10, cut width of meter_fill), the cursor sweep grows (6, cut width of cursor), a slider step lights its chevron with flash[0..2] (3),
// sliders ease one row after another (2 apart), reaching the suggested step blips fire[0..2] (6), the reply bars ease (8, cut widths of
// bar_plain / bar_edit), the dialog scales in (6, scale_pic) while its numbers count up (10, paint_ws_dialog count), the toast slides
// (4) and stays 2 s, a finished setup flips the card (scale X 1 -> 0 -> 1, scale_pic_x).
// ======================================================================================================================================
// ---- shared private helpers (lane 5b; lane 5c's dialog / help / guide / toast painters use them too) -----------------------------------
// Layout (1280 x 720 layout space). The ghost card left, the right panel beside it, both between the title slab (y 52..144) and the help
// bar (kAHelpY 560); the dialog centred over them; the toast under the top strip.
constexpr int kWsCardX = 36, kWsCardY = 150, kWsCardW = 400, kWsCardH = 402;
constexpr int kWsPanX = 452, kWsPanY = 150, kWsPanW = 792, kWsPanH = 402;
constexpr int kWsRowY = 62, kWsRowPitch = 41, kWsBandH = 38;          // the panel's rows (panel coordinates)
constexpr int kWsRowsAll = 7, kWsRowsBars = 5;                        // visible rows without / with the "Your ghost here" block
constexpr int kWsSlotW = 30, kWsSlotPitch = 34, kWsStripX = 262;      // the 7 chevron slots (-3..+3) of a slider row
constexpr int kWsLabelX = 36, kWsLabelW = 192;                        // a row's words
constexpr int kWsValX = 534;                                          // a slider's value words (left aligned, after the strip and its arrow)
constexpr int kWsValCX = kWsPanW - 170, kWsValW = 270;                // other rows: the value column's centre and width
constexpr int kWsBarX = 262, kWsBarW = 272, kWsBarH = 20;             // the reply bars' tracks (panel coordinates)
constexpr int kWsBarDY = 58, kWsBarPitch = 22;                        // the first bar's top under the block's top, the bars' pitch
constexpr int kWsMeterX = 24, kWsMeterY = 262, kWsMeterW = 352, kWsMeterH = 32;   // the Still you meter (card coordinates)
constexpr int kWsDlgW = 820, kWsDlgH = 420, kWsDlgY = 150;            // the Why? card / setup dialog
constexpr int kWsToastY = 104, kWsToastH = 64;
constexpr float kWsRowSc = 0.76f, kWsValSc = 0.76f, kWsSmallSc = 0.62f, kWsHelpSc = 0.72f;
constexpr float kWsDimAlpha = 0.55f;                                  // the window not in use, a dimmed arrow (Style A, design 10A.5)
constexpr double kWsFloor = 0.60;                                     // Still you's floor (design 9.2; jgw::kFloor)
// Palette (the tones Style A already uses; never colour alone: every value is also in words or digits)
struct WsTone { uint8_t r, g, b; };
constexpr WsTone kWsWhite{ 255, 255, 255 }, kWsGrey{ 190, 190, 190 }, kWsAmber{ 255, 204, 40 }, kWsGold{ 255, 214, 90 }, kWsDim{ 150, 150, 150 },
                 kWsInk{ 24, 24, 24 };                                // kWsInk: words on the light guide strip / the gold sweep
// Motion: pure functions of a 0..1 time (frame / frames), so a frame at a fixed time is always the same picture (deterministic)
inline float ws_clamp01(float t) { return t < 0 ? 0.0f : t > 1 ? 1.0f : t; }
inline float ws_lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float ws_t(int frame, int frames) { return frames <= 0 ? 1.0f : ws_clamp01(float(frame) / float(frames)); }
inline float ws_ease_out(float t) { t = ws_clamp01(t); const float u = 1 - t; return 1 - u * u * u; }                 // cubic: fast, then settles
inline float ws_ease_in(float t) { t = ws_clamp01(t); return t * t * t; }
inline float ws_ease_in_out(float t) { t = ws_clamp01(t); return t < 0.5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.0f) / 2; }
inline float ws_ease_out_back(float t, float k = 1.70158f) { t = ws_clamp01(t); const float u = t - 1; return 1 + (k + 1) * u * u * u + k * u * u; }   // overshoots, then settles (scale-ins)
// "one row after another": row i starts `gap` frames after row i - 1 and takes `frames`
inline float ws_stagger(int frame, int i, int gap, int frames) { return ws_ease_out(ws_t(frame - i * gap, frames)); }
// the card flip: scale X 1 -> 0 (old face) then 0 -> 1 (new face) over `frames`; back = the new face shows
inline float ws_flip_scale(int frame, int frames, bool* back)
{
    const float t = ws_t(frame, frames);
    if (back) *back = t >= 0.5f;
    return t < 0.5f ? 1 - ws_ease_in(t * 2) : ws_ease_out(t * 2 - 1);
}
// a value easing from a to b (the meter, a reply bar)
inline float ws_ease_value(float a, float b, int frame, int frames) { return ws_lerp(a, b, ws_ease_out(ws_t(frame, frames))); }
// Text: SpFt at (x, base line) with a tone and alpha; a soft dark drop under light words (as the help bar's)
inline float ws_tw(const Set& S, const std::string& s, float sc) { const jpskin::Painter P(S.art, nullptr); return P.tw(s, sc); }
inline std::string ws_fit(const Set& S, const std::string& s, float w, float sc) { const jpskin::Painter P(S.art, nullptr); return P.fit(s, w, sc); }
inline std::vector<std::string> ws_wrap(const Set& S, const std::string& s, float w, float sc, int maxl) { const jpskin::Painter P(S.art, nullptr); return wrap(P, s, w, sc, maxl); }
inline void ws_text(Canvas& c, const Set& S, float x, float base, const std::string& s, float sc, WsTone t, float al = 1.0f, bool drop = false)
{
    if (drop) for (int dy = 1; dy <= 2; dy++) c.text(S.art->font, x + 1, base + float(dy), s, sc, 0, 0, 0, 0.35f * al);
    c.text(S.art->font, x, base, s, sc, t.r, t.g, t.b, al);
}
inline void ws_text_c(Canvas& c, const Set& S, float cx, float base, const std::string& s, float sc, WsTone t, float al = 1.0f, bool drop = false)
{ ws_text(c, S, cx - ws_tw(S, s, sc) * 0.5f, base, s, sc, t, al, drop); }
inline void ws_text_r(Canvas& c, const Set& S, float rx, float base, const std::string& s, float sc, WsTone t, float al = 1.0f, bool drop = false)
{ ws_text(c, S, rx - ws_tw(S, s, sc), base, s, sc, t, al, drop); }
// Game-style lettering (the owner 2026-11-30: never plain system-looking text): SpFt filled with a top-to-bottom two-tone ramp (as the
// game's own label art: light at the top, deeper at the base line), a dark rim `rim` px round every letter, and a soft drop under it.
// (x, base line) as ws_text; pure and deterministic.
struct WsInk { WsTone top, bottom; };
constexpr WsInk kWsInkWhite{ { 255, 255, 255 }, { 206, 210, 222 } }, kWsInkGrey{ { 214, 214, 220 }, { 160, 162, 172 } },
                kWsInkGold{ { 255, 240, 150 }, { 236, 150, 24 } }, kWsInkAmber{ { 255, 222, 110 }, { 232, 160, 30 } },
                kWsInkDim{ { 150, 150, 156 }, { 112, 112, 120 } };
inline void ws_text_o(Canvas& c, const Set& S, float x, float base, const std::string& s, float sc, WsInk ink, float al = 1.0f, float rim = 2.0f)
{
    const jpart::Font& F = S.art->font;
    if (s.empty() || !F.ok()) return;
    const int pad = int(std::ceil(rim)) + 4;
    const float tw = F.width(s, sc), top = base - F.base * sc;
    const int W = int(std::ceil(tw)) + 2 * pad, H = int(std::ceil(F.line * sc)) + 2 * pad;
    const int ox = int(std::floor(x)) - pad, oy = int(std::floor(top)) - pad;
    Canvas t; t.make(W, H);
    t.text(F, x - ox, base - oy, s, sc, 255, 255, 255, 1.0f);
    std::vector<float> A(size_t(W) * H), O(size_t(W) * H, 0.0f);
    for (size_t i = 0; i < A.size(); i++) A[i] = std::min(1.0f, t.c[i * 4 + 3]);
    const int R = int(std::ceil(rim));
    for (int y = 0; y < H; y++) for (int xx = 0; xx < W; xx++) {
        float best = 0;
        for (int dy = -R; dy <= R && best < 1; dy++) for (int dx = -R; dx <= R; dx++) {
            const int u = xx + dx, v = y + dy; if (u < 0 || v < 0 || u >= W || v >= H) continue;
            const float a = A[size_t(v) * W + u]; if (a <= best) continue;
            const float wgt = std::clamp(rim + 0.5f - std::sqrt(float(dx * dx + dy * dy)), 0.0f, 1.0f);
            best = std::max(best, a * wgt);
        }
        O[size_t(y) * W + xx] = best;
    }
    const float gy0 = base - F.cap * sc - oy, gy1 = base - oy;   // the ramp spans the capitals
    for (int y = 0; y < H; y++) {
        const float g = std::clamp((y - gy0) / std::max(1.0f, gy1 - gy0), 0.0f, 1.0f);
        const float fr = ws_lerp(ink.top.r, ink.bottom.r, g) / 255.0f, fg = ws_lerp(ink.top.g, ink.bottom.g, g) / 255.0f, fb = ws_lerp(ink.top.b, ink.bottom.b, g) / 255.0f;
        for (int xx = 0; xx < W; xx++) {
            const size_t i = size_t(y) * W + xx;
            // the drop: the rim's shape 2 px right, 3 px down
            const int sx = xx - 2, sy = y - 3;
            const float sh = (sx >= 0 && sy >= 0) ? O[size_t(sy) * W + sx] * 0.45f * al : 0.0f;
            if (sh > 0) c.over(ox + xx, oy + y, 0, 0, 0, sh);
            const float o = O[i] * al;
            if (o > 0) c.over(ox + xx, oy + y, 0.06f * o, 0.04f * o, 0.03f * o, o);   // the rim: near black, a little warm
            const float f = A[i] * al;
            if (f > 0) c.over(ox + xx, oy + y, fr * f, fg * f, fb * f, f);
        }
    }
}
inline void ws_text_oc(Canvas& c, const Set& S, float cx, float base, const std::string& s, float sc, WsInk ink, float al = 1.0f, float rim = 2.0f)
{ ws_text_o(c, S, cx - ws_tw(S, s, sc) * 0.5f, base, s, sc, ink, al, rim); }
inline void ws_text_or(Canvas& c, const Set& S, float rx, float base, const std::string& s, float sc, WsInk ink, float al = 1.0f, float rim = 2.0f)
{ ws_text_o(c, S, rx - ws_tw(S, s, sc), base, s, sc, ink, al, rim); }
inline WsInk ws_ink(WsTone t)
{
    auto is = [&t](WsTone u) { return t.r == u.r && t.g == u.g && t.b == u.b; };
    return is(kWsGold) ? kWsInkGold : is(kWsAmber) ? kWsInkAmber : is(kWsDim) ? kWsInkDim : is(kWsGrey) ? kWsInkGrey : kWsInkWhite;
}
// A number counting up (the Why? card's big numbers): every digit run in `s` shown at ease_out(count) of its value ("31%" at 0.5 -> "27%")
inline std::string ws_count_word(const std::string& s, float count)
{
    const float k = ws_ease_out(count);
    std::string o;
    for (size_t i = 0; i < s.size();) {
        if (s[i] < '0' || s[i] > '9') { o += s[i++]; continue; }
        long v = 0; size_t j = i; while (j < s.size() && s[j] >= '0' && s[j] <= '9' && j - i < 9) v = v * 10 + (s[j++] - '0');
        o += std::to_string(long(std::lround(double(v) * k)));
        i = j;
    }
    return o;
}
// Pictures: a canvas as a Pic at (x, y); a copy with its alpha multiplied (the overlay has no alpha: fades are pre-made copies)
inline Pic ws_alpha(const Pic& p, float a)
{
    Pic o = p; a = ws_clamp01(a);
    for (size_t i = 3; i < o.px.size(); i += 4) o.px[i] = uint8_t(o.px[i] * a + 0.5f);
    return o;
}
struct WsRow {
    std::string label, value;                  // SpFt words (Model::label / value), ASCII
    int kind = 0;                              // jgw::RowKind: 0 value (arrows on the selected row), 1 action (Cross + value), 2 read-only, 3 locked
    int type = -1;                             // jgw::RowType (R_PRESET, R_SLIDER, R_STILL, R_PREVIEW, R_USE, ...)
    bool sel = false, dim = false;             // the cursor is on it; shown dim (a waiting line, My best not ready)
    int keys = 0;                              // extra buttons it takes: 1 Square, 2 Triangle, 4 Select (jgt::RowKeys)
    // a slider (R_SLIDER), -3..+3: the chevrons are NOT painted into the panel (WsSprites, each frame); the panel keeps their place free
    int step = 0, sugg_step = 0; bool sugg = false, floor_lo = false, floor_hi = false;   // floor_*: that value arrow is dimmed (55 %)
    double meter = -1;                         // R_STILL: 0..1 (its words; the bar is the meter sprites)
};
struct WsCard {                                // the Why? card (kind 0) or the "Coming next" card (kind 1): jgw::Model::Card
    int kind = 0;
    std::string title, from, big_a, big_b, label_a, label_b, size_a, size_b, act1, act2;   // act1: the Cross capsule, act2: the Square one ("" none)
    double pa = 0, pb = 0; bool bars = false; std::vector<std::string> lines;
};
struct WsSetup { int step = 0, steps = 4; std::string title, body, body2, take, change, back; };   // jgw::Model::Setup (Cross / Square / Circle)
struct WsBars { bool ok = false; std::string situation; int n = 0; std::string words[3]; double plain[3] = {}, edited[3] = {}; };   // "Your ghost here"
// the guide strip: glyph 0 Cross, 1 Circle, 2 Up / Down, 3 Left / Right, 4 Square, 5 Triangle, 6 Select, 7 L1 / R1, 8 Start
struct WsKey { int glyph = 0; std::string word; };
struct WsView {
    // the ghost card (left): whose ghost it is and how much is still them
    std::string name, tags, level_word;        // the ghost's name, its style tags (amber), "Normal"
    int level = 2, portrait = -1, costume = 0; // portrait: the character id of its Character Select icon (-1 none)
    bool practice = false;                     // not the player's own ghost: "Tuned for your practice"
    double still = 1;                          // Still you 0..1 (the words; the meter's fill is per frame)
    std::vector<std::string> cats; int cat = 0, focus = 1;   // the Workshop's pages (Simple, Suggested) on the card; focus 0 = that list
    // the right panel
    std::string rtitle; std::vector<WsRow> rows; int scroll = 0;
    bool show_bars = false; WsBars bars;       // the "Your ghost here" block under the rows (Simple page)
    std::string help;                          // the help bar (90 letters)
    std::vector<WsKey> keys;                   // the guide strip
    int screen = 0;                            // jgw::Screen: 0 rows, 4 card, 5 setup step (the dialog over the rows)
    WsCard card; WsSetup setup;
    std::string toast;                         // "" none
    // the paint caches' keys (the caller repaints a picture only when its key moves)
    std::string key_card() const;
    std::string key_panel() const;
    std::string key_dialog() const;
};
struct WsRect { int x = 0, y = 0, w = 0, h = 0; };
// Where things are on the screen (the per-frame blits and cut widths)
struct WsGeom {
    WsRect card, panel, meter;                 // the ghost card, the right panel, the Still you meter's bar
    std::vector<WsRect> row;                   // each visible row's band (row k = rows[scroll + k])
    std::vector<std::vector<WsRect>> slot;     // per visible row: 7 chevron slots (-3..+3, left to right) when it is a slider, else empty
    WsRect bar[3];                             // the reply bars' tracks ("Your ghost here")
    WsRect dialog, toast;                      // the card / setup dialog; the toast
    int visible_rows = 6;
};
// The small pictures the caller moves or cuts each frame (made once per Set)
struct WsSprites {
    Pic chev_on[7], chev_off[7];               // a lit / unlit chevron per slot (the right half the game's level_00x, yellow to red,
                                               // pointing right; the left half mirrored; unlit = the grey one), sized to WsGeom.slot
    Pic chev_sugg[7];                          // the hollow "suggested" chevron (the lit one faint, with a gold mark under it)
    Pic flash[3];                              // pause_cursorline_000 glow over a chevron that just lit, 3 strengths (strong to faint)
    Pic fire[3];                               // main_menu_fire_001 blip when a slider reaches its suggested step, 3 strengths
    Pic cursor;                                // the selected row's sweep (pause_cursor_000 + its line), WsGeom.row's size
    Pic meter_track, meter_fill;               // grade_ar_000 / grade_ar_001 at WsGeom.meter's size
    Pic bar_track, bar_plain, bar_edit;        // the reply bars: track, the plain share (dim fill), the edited share (gold fill), WsGeom.bar's size
    bool ok() const { return cursor.w > 0 && meter_fill.w > 0; }
};
inline bool ws_ok(const Set& S) { return S.style_a(); }   // the Workshop draws only in Style A (else the menu keeps the Ghost category's rows)
// visible rows of the panel: fewer when the "Your ghost here" block sits under them
inline int ws_visible_rows(const WsView& v) { return v.show_bars ? kWsRowsBars : kWsRowsAll; }
// the "Your ghost here" block's top (panel coordinates)
inline int ws_bars_top() { return kWsRowY + kWsRowsBars * kWsRowPitch + 2; }
// the "Move odds" subhead (the situation): from x kWsSitX to the panel's right edge, words at kWsSitSc (shrunk to 62 % of it at most)
constexpr int kWsSitX = 30;
constexpr float kWsSitSc = 0.58f;
// does a situation line fit its plate without "..."? (the plate shrinks words before it cuts them)
inline bool ws_sit_fits(const Set& S, const std::string& s)
{
    const float w = float(kWsPanW - 30 - kWsSitX) - 20;
    return ws_tw(S, s, kWsSitSc * 0.62f) <= w;
}
inline WsGeom ws_geom(const Set& S, const WsView& v)
{
    WsGeom g;
    g.card = { kWsCardX, kWsCardY, kWsCardW, kWsCardH };
    g.panel = { kWsPanX, kWsPanY, kWsPanW, kWsPanH };
    g.meter = { kWsCardX + kWsMeterX, kWsCardY + kWsMeterY, kWsMeterW, kWsMeterH };
    g.visible_rows = ws_visible_rows(v);
    const int n = int(v.rows.size());
    for (int k = 0; k < g.visible_rows && v.scroll + k < n; k++) {
        const WsRow& r = v.rows[size_t(v.scroll + k)];
        const int y = kWsPanY + kWsRowY + k * kWsRowPitch;
        g.row.push_back({ kWsPanX + 18, y, kWsPanW - 36, kWsBandH });
        std::vector<WsRect> sl;
        if (r.type == 1 /* jgw::R_SLIDER */)
            for (int i = 0; i < 7; i++) sl.push_back({ kWsPanX + kWsStripX + i * kWsSlotPitch, y + (kWsBandH - kWsSlotW) / 2, kWsSlotW, kWsSlotW });
        g.slot.push_back(sl);
    }
    const int by = kWsPanY + ws_bars_top();
    for (int i = 0; i < 3; i++) g.bar[i] = { kWsPanX + kWsBarX, by + kWsBarDY + i * kWsBarPitch, kWsBarW, kWsBarH };
    g.dialog = { (1280 - kWsDlgW) / 2, kWsDlgY, kWsDlgW, kWsDlgH };
    int tw = 0;
    if (!v.toast.empty() && S.art && S.art->font.ok()) tw = int(ws_tw(S, v.toast, 0.8f));
    const int TW = std::min(1220, std::max(320, tw + 64));
    g.toast = { (1280 - TW) / 2, kWsToastY, TW, kWsToastH };
    return g;
}
// ---- lane 5b: the pictures (sprites, back, ghost card, panel) and the scalers --------------------------------------------------------------
// Which slot (0..6 = -3..+3) is lit at a step: the centre always (the neutral mark), then from the centre out to the step on its side. The
// caller draws chev_on / chev_off per slot, then chev_sugg OVER the suggested slot (ws_slot_of(sugg_step)) when the row has a suggestion.
inline bool ws_slot_lit(int step, int i)
{
    const int v = i - 3;
    if (v == 0) return true;
    return step != 0 && (v > 0) == (step > 0) && std::abs(v) <= std::abs(step);
}
inline int ws_slot_of(int step) { return std::clamp(step, -3, 3) + 3; }
// the game's chevron for a slot: level_001..008 yellow to red, stronger away from the centre; the right half points right, the left half is
// the same picture mirrored (pointing left); the centre is level_001
inline const Image* ws_level_src(const Set& S, int i)
{
    if (!S.menu) return nullptr;
    static const int pick[4] = { 1, 3, 5, 8 };   // |v| 0..3
    const Image& im = S.menu->level[pick[std::min(3, std::abs(i - 3))]];
    return im.ok() ? &im : nullptr;
}
// a greyed copy (the unlit chevron: level_010 is not in the set we read, so the lit one in grey stands in)
inline Image ws_grey(const Image& s, float k = 0.42f, float a = 0.85f)
{
    Image o = s;
    for (size_t i = 0; i + 3 < o.px.size(); i += 4) {
        const float l = (o.px[i] * 0.3f + o.px[i + 1] * 0.59f + o.px[i + 2] * 0.11f) * k;
        o.px[i] = o.px[i + 1] = o.px[i + 2] = uint8_t(std::clamp(l, 0.0f, 255.0f));
        o.px[i + 3] = uint8_t(o.px[i + 3] * a);
    }
    return o;
}
inline Image ws_image(const Pic& p) { Image im; im.w = p.w; im.h = p.h; im.px = p.px; return im; }
// a picture fitted (aspect kept) and centred in W x H at (x, y)
inline void ws_fit_image(Canvas& c, const Image& im, float x, float y, float W, float H, float al, jpskin::Mode md = jpskin::OVER)
{
    if (!im.ok()) return;
    const float k = std::min(W / im.w, H / im.h), w = im.w * k, h = im.h * k;
    c.image(im, 0, 0, float(im.w), float(im.h), x + (W - w) * 0.5f, y + (H - h) * 0.5f, w, h, al, md);
}
// Which way a chevron picture points, read from the picture itself (the disc's level_00x is taken as it is, not assumed): a ">" has its
// middle rows further right than its top and bottom rows. true = right (or no shape to tell).
inline bool ws_points_right(const Image& im)
{
    if (!im.ok()) return true;
    double mid = 0, mn = 0, out = 0, on = 0;
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
        const int al = im.px[(size_t(y) * im.w + x) * 4 + 3]; if (al < 100) continue;
        const bool m = y >= im.h / 3 && y < im.h - im.h / 3;
        (m ? mid : out) += x; (m ? mn : on) += 1;
    }
    if (mn < 1 || on < 1) return true;
    return mid / mn >= out / on;
}
inline Pic ws_chevron(const Set& S, int i, bool unlit)
{
    Pic p; const Image* src = ws_level_src(S, i);
    if (!src) return p;
    const bool want_right = i >= 3;   // the right half (and the centre) points right, the left half left, whatever way the disc's picture faces
    const Image im = ws_points_right(*src) == want_right ? *src : mirror_x(*src);
    Canvas c; c.make(kWsSlotW, kWsSlotW);
    ws_fit_image(c, unlit ? ws_grey(im) : im, 1, 1, kWsSlotW - 2.0f, kWsSlotW - 2.0f, 1.0f);
    return finish(c, 0, 0);
}
// The hollow "suggested" mark: the chevron's own outline (from its alpha) in gold, and the game's thin gold line under it. Drawn OVER the
// slot's lit or unlit chevron, so it shows at every step -3..+3, lit or not.
inline Pic ws_chevron_sugg(const Set& S, int i)
{
    const Pic lit = ws_chevron(S, i, false);
    if (lit.w <= 0) return lit;
    const int W = lit.w, H = lit.h;
    auto A = [&](int x, int y) { return (x < 0 || y < 0 || x >= W || y >= H) ? 0 : int(lit.px[(size_t(y) * W + x) * 4 + 3]); };
    Pic o = lit; std::fill(o.px.begin(), o.px.end(), uint8_t(0));
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        int lo = 255, hi = 0;
        for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) { lo = std::min(lo, A(x + dx, y + dy)); hi = std::max(hi, A(x + dx, y + dy)); }
        const int edge = std::min(255, (hi - lo) * 2);   // a ~2 px ring on the chevron's edge
        if (edge <= 0) continue;
        uint8_t* q = &o.px[(size_t(y) * W + x) * 4];
        q[0] = kWsGold.r; q[1] = kWsGold.g; q[2] = kWsGold.b; q[3] = uint8_t(edge);
    }
    if (S.menu && S.menu->gold_line.ok()) {   // the mark under it
        Canvas c; c.make(W, H);
        c.image(ws_image(o), 0, 0, float(W), float(H), 1.0f);
        const Image& gl = S.menu->gold_line;
        for (int r = 0; r < 2; r++) c.image(gl, 0, 0, float(gl.w), float(gl.h), 3, H - 4.0f, W - 6.0f, 4, 1.0f);
        return finish(c, 0, 0);
    }
    return o;
}
// an additive game picture (GLOW) as a straight-alpha sprite, w x h, at strength al
inline Pic ws_glow_pic(const Image& im, int w, int h, float al)
{
    Pic p; if (!im.ok()) return p;
    Canvas c; c.make(w, h);
    c.image(im, 0, 0, float(im.w), float(im.h), 0, 0, float(w), float(h), al, jpskin::GLOW);
    return finish(c, 0, 0);
}
inline Pic ws_stretch(const Image& im, int w, int h)
{
    Pic p; if (!im.ok()) return p;
    Canvas c; c.make(w, h);
    c.image(im, 0, 0, float(im.w), float(im.h), 0, 0, float(w), float(h), 1.0f);
    return finish(c, 0, 0);
}
inline WsSprites ws_sprites(const Set& S)
{
    WsSprites o;
    if (!ws_ok(S)) return o;
    const jpart::Art& a = *S.art; const jpart::MenuA& m = *S.menu;
    for (int i = 0; i < 7; i++) { o.chev_on[i] = ws_chevron(S, i, false); o.chev_off[i] = ws_chevron(S, i, true); o.chev_sugg[i] = ws_chevron_sugg(S, i); }
    static const float k3[3] = { 1.0f, 0.6f, 0.3f };
    for (int f = 0; f < 3; f++) {
        o.flash[f] = ws_glow_pic(a.cursorline, kWsSlotW + 12, kWsSlotW + 12, k3[f]);   // spills a little over the chevron's edge
        o.fire[f] = ws_glow_pic(m.fire, 64, 40, k3[f]);
    }
    {   // the selected row (the owner 2026-11-30: no flat yellow under the words): the pause cursor's sweep kept soft (a warm wash fading to
        // the right), its bright glow line under the row at full strength, and the Main Menu's flame at the row's left end
        const float W = kWsPanW - 36.0f, H = float(kWsBandH);
        Canvas c; c.make(kWsPanW - 36, kWsBandH);
        // a dark plate (the pause panel's own centre, deepened), the cursor's gold glow line along its foot and a faint one along its top,
        // and the pause value arrow at its left pointing at the row: the words stay on dark, with no yellow block behind them
        const Image& pc = a.pl[4];
        c.image(pc, 0, 0, float(pc.w), float(pc.h), 0, 0, W, H, 0.85f, jpskin::OVER, 0.55f, 0.55f, 0.55f);
        c.image(a.cursorline, 0, 0, float(a.cursorline.w), 26, 0, H - 12, W, 14, 1.0f, jpskin::GLOW);
        c.image(a.cursorline, 0, 0, float(a.cursorline.w), 26, 0, -5, W, 9, 0.45f, jpskin::GLOW);
        const Image& ar = S.menu->yaz.ok() ? S.menu->yaz : S.extra.arrow_r;
        if (ar.ok()) { const float ah = 18, aw = ar.w * (ah / ar.h); c.image(ar, 0, 0, float(ar.w), float(ar.h), 0, (H - ah) * 0.5f, aw, ah, 1.0f); }
        o.cursor = finish(c, 0, 0); }
    const WsArt& A = S.extra.ws;
    if (A.gauge_ok()) {   // the fight HUD's stamina gauge: base + frame, and the orange fill + frame (one frame either side of the cut); the 60 %
                          // floor mark (battle_st_memory_000) baked into both, so it shows over the fill and the empty part alike
        auto gauge = [&](bool fill) {
            Canvas c; c.make(kWsMeterW, kWsMeterH);
            c.image(fill ? A.st_fill : A.st_base, 0, 0, float(kWsMeterW), float(kWsMeterH), 1.0f);
            c.image(A.st_frame, 0, 0, float(kWsMeterW), float(kWsMeterH), 1.0f);
            if (A.st_mark.ok()) { const float mw = A.st_mark.w * (float(kWsMeterH) / A.st_mark.h); c.image(A.st_mark, float(kWsMeterW * kWsFloor) - mw * 0.5f, 0, mw, float(kWsMeterH), 1.0f); }
            return finish(c, 0, 0);
        };
        o.meter_track = gauge(false); o.meter_fill = gauge(true);
    } else { o.meter_track = ws_stretch(m.grade0, kWsMeterW, kWsMeterH); o.meter_fill = ws_stretch(m.grade1, kWsMeterW, kWsMeterH); }
    if (A.st_base.ok() && A.st_frame.ok() && A.st_cyan.ok() && A.st_gold.ok()) {
        // the Move odds bars (QA round 2): one fight HUD gauge per move at a readable height: base + frame, the share now in its cyan fill,
        // the share after the edits in its yellow fill, each with the frame on top (the same frame either side of a cut)
        // the gauge pictures are 264 x 32 with the bar in a thin band: only that band (the frame's ink rows and columns, + 1 px) is stretched
        // to the bar's height, so the bar reads at 20 px instead of a sliver
        int fy0 = A.st_frame.h, fy1 = -1, fx0 = A.st_frame.w, fx1 = -1;
        for (int y = 0; y < A.st_frame.h; y++) for (int x = 0; x < A.st_frame.w; x++)
            if (A.st_frame.px[(size_t(y) * A.st_frame.w + x) * 4 + 3] > 24) { fy0 = std::min(fy0, y); fy1 = std::max(fy1, y); fx0 = std::min(fx0, x); fx1 = std::max(fx1, x); }
        if (fy1 < 0) { fy0 = 0; fy1 = A.st_frame.h - 1; fx0 = 0; fx1 = A.st_frame.w - 1; }
        fy0 = std::max(0, fy0 - 1); fy1 = std::min(A.st_frame.h - 1, fy1 + 1);
        const float kx = float(A.st_base.w) / A.st_frame.w, ky = float(A.st_base.h) / A.st_frame.h;   // the pieces share one size (264 x 32)
        auto bar = [&](const Image* fill) {
            Canvas c; c.make(kWsBarW, kWsBarH);
            const Image& f = fill ? *fill : A.st_base;
            c.image(f, fx0 * kx, fy0 * ky, (fx1 - fx0 + 1) * kx, (fy1 - fy0 + 1) * ky, 0, 0, float(kWsBarW), float(kWsBarH), 1.0f);
            c.image(A.st_frame, float(fx0), float(fy0), float(fx1 - fx0 + 1), float(fy1 - fy0 + 1), 0, 0, float(kWsBarW), float(kWsBarH), 1.0f);
            return finish(c, 0, 0);
        };
        o.bar_track = bar(nullptr); o.bar_plain = bar(&A.st_cyan); o.bar_edit = bar(&A.st_gold);
    } else if (A.bars_ok()) {   // Results' small gauges, at their own 16 px height: the plain share cyan, the edited share gold
        o.bar_track = ws_stretch(A.g_track, kWsBarW, kWsBarH); o.bar_plain = ws_stretch(A.g_cyan, kWsBarW, kWsBarH); o.bar_edit = ws_stretch(A.g_gold, kWsBarW, kWsBarH);
    } else {
        o.bar_track = ws_stretch(m.grade0, kWsBarW, kWsBarH);
        if (m.grade1.ok()) { o.bar_edit = ws_stretch(m.grade1, kWsBarW, kWsBarH); o.bar_plain = ws_stretch(ws_grey(m.grade1, 0.8f, 0.9f), kWsBarW, kWsBarH); }
    }
    return o;
}
// ---- the back: the purple comic strips, the title slab with "Ghost" in the gold face and "Workshop" in chrome ---------------------------
inline std::vector<Pic> paint_ws_back(const Set& S, const WsView& v)
{
    (void)v;
    std::vector<Pic> out;
    if (!ws_ok(S)) return out;
    const jpart::MenuA& m = *S.menu;
    const jpart::Image& up = m.comic_up[5].ok() ? m.comic_up[5] : m.comic_up[0];
    const jpart::Image& dn = m.comic_dn[5].ok() ? m.comic_dn[5] : m.comic_dn[0];
    {   Canvas c; c.make(1280, 150);
        c.image(up, 0, -6, 1280, float(up.h), 1.0f);
        c.image(m.title_bar, -40, 52, 760, 92, 1.0f);
        const jlface::Label L = jlface::render_fit(S.faces->gold, "Ghost", kATitleCap, 300);
        const float sc = S.art->font.cap > 0 ? kATitleCap / float(S.art->font.cap) : 1.0f;
        const float gw = L.ok() ? float(L.img.w - L.left) : ws_tw(S, "Ghost", sc);
        face_say(c, S, &S.faces->gold, 70, 112, "Ghost", kATitleCap, 300, 1.0f, false);
        const float x2 = 70 + gw + 18;
        face_say(c, S, &S.faces->off, x2, 112, "Workshop", kATitleCap * 0.9f, 640 - x2, 1.0f, false);
        out.push_back(finish(c, 0, 0)); }
    {   Canvas c; c.make(1280, 58); c.image(dn, 0, 0, 1280, float(dn.h), 1.0f); out.push_back(finish(c, 0, 720 - 58)); }
    return out;
}
// ---- the ghost card (left): whose ghost it is and how much is still them --------------------------------------------------------------
inline std::string ws_initials(const std::string& n)
{
    std::string o; bool start = true;
    for (char ch : n) {
        if (ch == ' ' || ch == '_' || ch == '-') { start = true; continue; }
        if (start && o.size() < 2 && ch > 32 && ch < 127) o += char(std::toupper((unsigned char)ch));
        start = false;
    }
    return o.empty() ? std::string("?") : o;
}
inline std::string ws_pct(double f) { return std::to_string(int(std::lround(std::clamp(f, 0.0, 1.0) * 100))) + "%"; }
// Card layout (card coordinates). The info block: the online Player Info card (pl_000) with the name on its gold band, the gold slanted
// portrait frame (waku_l_001), tags and level beside it; then Still you (label, gold timer digits, the fight HUD gauge); then the pages.
constexpr int kWsInfoBX = 8, kWsInfoBY = 8, kWsInfoBW = 384, kWsInfoBH = 208;                 // the info block (pl_000 at 0.69)
constexpr int kWsPortX = 16, kWsPortY = 66, kWsPortS = 140;                                    // the portrait frame: x, y, width (height kWsPortH)
constexpr int kWsPortH = 90;
constexpr int kWsInfoX = 172, kWsInfoW = kWsCardW - kWsInfoX - 18;                             // tags, level, notes
constexpr int kWsPagesY = 318, kWsPagesPitch = 36, kWsPagesMax = 2;
// a line for a cut-out face, cut with "..." to the width it would have at that cap in SpFt (the face then fits it without squeezing it thin)
inline std::string ws_face_fit(const Set& S, const std::string& s, float cap, float maxw)
{
    const float sc = S.art && S.art->font.cap > 0 ? cap / float(S.art->font.cap) : 1.0f;
    return ws_fit(S, s, maxw, sc);
}
// the columns a picture has ink in (alpha > 40): its left and right
inline void ws_ink_span(const Image& im, int* x0, int* x1)
{
    *x0 = im.w; *x1 = -1;
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) if (im.px[(size_t(y) * im.w + x) * 4 + 3] > 40) { *x0 = std::min(*x0, x); *x1 = std::max(*x1, x); }
    if (*x1 < 0) { *x0 = 0; *x1 = im.w - 1; }
}
// A number in one of the game's digit faces (the timer's gold set, the Results' chrome set): every digit its picture at height h, advanced
// by its ink width + 2 (as the game sets them); '/' and '.' from the set when it has them (index 10); anything else ('%', letters) in
// lettered SpFt (ws_text_o) sized to the digits. A soft dark drop under the digits. Returns the width; c = nullptr measures only.
inline float ws_digits(Canvas* c, const Set& S, const Image* set, const std::string& s, float x, float base, float h, WsInk ink, float al = 1.0f, char ten = '/')
{
    const float sc = S.art->font.cap > 0 ? h * 0.52f / float(S.art->font.cap) : 0.6f;
    float w = 0;
    for (char ch : s) {
        const int d = ch >= '0' && ch <= '9' ? ch - '0' : ch == ten ? 10 : -1;
        if (d >= 0 && set[d].ok()) {
            int x0, x1; ws_ink_span(set[d], &x0, &x1);
            const float k = h / float(set[d].h), iw = (x1 - x0 + 1) * k;
            if (c) {
                const float dx = x + w - x0 * k, dy = base - h * 0.86f;
                c->image(set[d], 0, 0, float(set[d].w), float(set[d].h), dx + 2, dy + 2, set[d].w * k, h, 0.5f * al, jpskin::OVER, 0, 0, 0);
                c->image(set[d], 0, 0, float(set[d].w), float(set[d].h), dx, dy, set[d].w * k, h, al);
            }
            w += iw + 2;
        } else {
            const std::string t(1, ch);
            if (c && ch != ' ') ws_text_o(*c, S, x + w + 1, base - h * 0.14f, t, sc, ink, al, 1.5f);
            w += ws_tw(S, t, sc) + 3;
        }
    }
    return w;
}
// a lettered fallback number when the digit set is missing (same place, SpFt with rim and ramp)
inline float ws_number(Canvas* c, const Set& S, const Image* set, bool set_ok, const std::string& s, float x, float base, float h, WsInk ink, bool right, float al = 1.0f, char ten = '/')
{
    if (set_ok) {
        const float w = ws_digits(nullptr, S, set, s, 0, 0, h, ink, al, ten);
        if (c) ws_digits(c, S, set, s, right ? x - w : x, base, h, ink, al, ten);
        return w;
    }
    const float sc = S.art->font.cap > 0 ? h * 0.62f / float(S.art->font.cap) : 0.8f, w = ws_tw(S, s, sc);
    if (c) ws_text_o(*c, S, right ? x - w : x, base, s, sc, ink, al, 2.0f);
    return w;
}
// the soft rule (Results' battle_result_line_000; else the pause header rule)
inline void ws_rule(Canvas& c, const Set& S, float x, float y, float w, float al)
{
    const WsArt& A = S.extra.ws;
    if (A.line.ok()) c.image(A.line, 0, 0, float(A.line.w), float(A.line.h), x, y, w, 6, al);
    else c.image(S.art->rule, x, y, w, 8, al);
}
// ---- lane 5d: the ghost card (owner 2026-11-30: native look, concise lines that say what they show; "Still you" is "ORIGINAL PLAY") ------
// The card says four things, each once: whose ghost it is (tab + name), how it plays (Style, from the model's tags), how hard it is (Level),
// and how much of it is still the player's own play (ORIGINAL PLAY: gold timer digits over the fight HUD gauge, never under the 60 % floor).
// Its words come from ws5d_card_words only (the test reads them there: never "Still you", never a win / loss count).
struct Ws5dWords { std::string tab, name, style, level, label, floor; };
inline std::string ws5d_lower(std::string s)   // "Rushdown, Guards a lot" -> "rushdown, guards a lot" (an all-caps word stays: "AI")
{
    for (size_t i = 0; i < s.size(); i++) {
        const bool start = i == 0 || s[i - 1] == ' ';
        const bool caps_word = i + 1 < s.size() && std::isupper((unsigned char)s[i + 1]);
        if (start && !caps_word) s[i] = char(std::tolower((unsigned char)s[i]));
    }
    return s;
}
inline Ws5dWords ws5d_card_words(const WsView& v)
{
    Ws5dWords w;
    w.tab = v.practice ? "PRACTICE GHOST" : "YOUR GHOST";
    w.name = v.name.empty() ? std::string("Your ghost") : v.name;
    if (!v.tags.empty()) w.style = ws5d_lower(v.tags);   // only the model's own tags (read from the recorded fights); none -> no Style line
    w.level = v.level_word.empty() ? std::string("Normal") : v.level_word;
    w.label = "ORIGINAL PLAY";
    w.floor = "min " + std::to_string(int(std::lround(kWsFloor * 100))) + "%";   // as the panel's kWsFloorWords
    return w;
}
// "Key value" in lettered SpFt: the key small and grey, the value white, cut with "..." to the width left
inline void ws5d_kv(Canvas& c, const Set& S, float x, float base, float maxw, const std::string& key, const std::string& val, float sc)
{
    const float ks = sc * 0.78f;
    ws_text_o(c, S, x, base, key, ks, kWsInkGrey, 1.0f, 1.2f);
    const float kw = ws_tw(S, key, ks) + 8;
    ws_text_o(c, S, x + kw, base, ws_fit(S, val, maxw - kw, sc), sc, kWsInkWhite, 1.0f, 1.5f);
}
// The window of a frame picture (the transparent region round its centre, by flood fill): where its mask and portrait go. false: none.
inline bool ws5d_hole(const Image& f, int* x0, int* y0, int* x1, int* y1)
{
    if (!f.ok()) return false;
    auto clear = [&](int x, int y) { return f.px[(size_t(y) * f.w + x) * 4 + 3] < 60; };
    const int sx = f.w * 2 / 5, sy = f.h / 2;
    if (!clear(sx, sy)) return false;
    std::vector<uint8_t> seen(size_t(f.w) * f.h, 0);
    std::vector<std::pair<int, int>> st{ { sx, sy } };
    *x0 = f.w; *y0 = f.h; *x1 = -1; *y1 = -1;
    while (!st.empty()) {
        const auto [x, y] = st.back(); st.pop_back();
        if (x < 0 || y < 0 || x >= f.w || y >= f.h || seen[size_t(y) * f.w + x] || !clear(x, y)) continue;
        seen[size_t(y) * f.w + x] = 1;
        if (x == 0 || y == 0 || x == f.w - 1 || y == f.h - 1) return false;   // leaks out: not a closed frame
        *x0 = std::min(*x0, x); *y0 = std::min(*y0, y); *x1 = std::max(*x1, x); *y1 = std::max(*y1, y);
        st.push_back({ x + 1, y }); st.push_back({ x - 1, y }); st.push_back({ x, y + 1 }); st.push_back({ x, y - 1 });
    }
    return *x1 > *x0 && *y1 > *y0;
}
// A picture drawn to cover w x h (aspect kept, centred across, `focus_y` down), its alpha multiplied by `mask` stretched to w x h (the
// frame's slanted window). Without a mask: the covering picture.
inline Image ws5d_masked(const Image& pic, const Image& mask, int w, int h, float focus_y = 0.3f)
{
    Canvas c; c.make(w, h);
    if (pic.ok()) {
        const float k = std::max(float(w) / pic.w, float(h) / pic.h), dw = pic.w * k, dh = pic.h * k;
        c.image(pic, (w - dw) * 0.5f, (h - dh) * focus_y, dw, dh, 1.0f);
    }
    Image o; o.w = c.w; o.h = c.h; c.straight(o.px);
    if (mask.ok()) {
        Canvas mc; mc.make(w, h); mc.image(mask, 0, 0, float(w), float(h), 1.0f);
        for (size_t i = 0; i < size_t(o.w) * o.h; i++) o.px[i * 4 + 3] = uint8_t(o.px[i * 4 + 3] * std::clamp(mc.c[i * 4 + 3], 0.0f, 1.0f) + 0.5f);
    }
    return o;
}
// a lane 5d piece by texture name (empty when the disc did not give it)
inline const Image& ws5d_art(const Extra& e, const char* n) { static const Image none; const auto it = e.ws5d.find(n); return it == e.ws5d.end() ? none : it->second; }
// The Workshop's pages as the online search results' page bar (page_pl_000): L1 at its left, R1 at its right (the keys that turn the page),
// the page names between them (the open one in the gold face with the gold tab light at its left, the others in chrome, dimmed) and the
// pages list in use (v.focus 0): full strength; else the window not in use (55 %).
// Fallbacks per piece: the pause band for the bar, the game's gold line for the tab light, lettered SpFt for the count, words for the keys.
inline void ws5d_pages(Canvas& c, const Set& S, const WsView& v, float x, float y, float w, float h)
{
    const int n = std::min<int>(int(v.cats.size()), kWsPagesMax);
    if (n <= 0) return;
    const Extra& e = S.extra; const jpart::MenuA& m = *S.menu;
    const float al = v.focus == 0 ? 1.0f : kWsDimAlpha + 0.15f;
    const Image& bar = ws5d_art(e, "page_pl_000");
    if (bar.ok()) {   // the bar's gold rims kept, its middle deepened (the pause panel's centre over it) so gold words read on it
        c.image(bar, 0, 0, float(bar.w), float(bar.h), x, y, w, h, 1.0f);
        const Image& pc = S.art->pl[4];
        if (pc.ok()) c.image(pc, 0, 0, float(pc.w), float(pc.h), x + 4, y + h * 0.22f, w - 8, h * 0.56f, 0.7f, jpskin::OVER, 0.4f, 0.4f, 0.4f);
    }
    else band(c, *S.art, x, y + 4, w, h - 8, 1.0f);
    // L1 / R1
    const float gs = 30, gy = y + (h - gs) * 0.5f;
    auto key = [&](const Image& g, float gx, const char* word) {
        if (g.ok()) c.image(g, 0, 0, float(g.w), float(g.h), gx, gy, gs * g.w / float(g.h), gs, al);
        else ws_text_oc(c, S, gx + gs * 0.5f, y + h * 0.5f + 7, word, 0.56f, kWsInkGrey, al, 1.4f);
    };
    key(e.btn_l1, x + 8, "L1");
    const float rw = e.btn_r1.ok() ? gs * e.btn_r1.w / float(e.btn_r1.h) : gs;
    key(e.btn_r1, x + w - 8 - rw, "R1");
    // the names, evenly between L1 and R1 (no page count: the open page's gold and the keys say it)
    const float nx0 = x + 8 + gs + 14, nx1 = x + w - 8 - rw - 14, cell = (nx1 - nx0) / float(n);
    const Image& tl = ws5d_art(e, "tab_light_000");
    for (int i = 0; i < n; i++) {
        const bool on = i == v.cat;
        const std::string& s = v.cats[size_t(i)];
        const float cap = on ? 21.0f : 18.0f, maxw = cell - 20, cx = nx0 + cell * (float(i) + 0.5f);
        const std::string t = ws_face_fit(S, s, cap * 0.7f, maxw);   // cut only past what the face can shrink to (70 %)
        const float sc = S.art->font.cap > 0 ? cap / float(S.art->font.cap) : 1.0f;
        const float tw = std::min(maxw, jlface::advance(on ? S.faces->gold : S.faces->off, t, cap) > 0 ? jlface::advance(on ? S.faces->gold : S.faces->off, t, cap) : ws_tw(S, t, sc)), tx = cx - tw * 0.5f, tb = y + h * 0.5f + 10.0f;
        if (on) {
            if (tl.ok()) c.image(tl, 0, 0, float(tl.w), float(tl.h) * 0.6f, tx - 14, y + 9, 7, h - 18, al);
            else if (m.gold_line.ok()) c.image(m.gold_line, 0, 0, float(m.gold_line.w), float(m.gold_line.h), tx, y + h - 9, tw, 3, al);
            face_say(c, S, &S.faces->gold, tx, tb, t, cap, maxw, al, false);
        } else face_say(c, S, &S.faces->off, tx, tb, t, cap, maxw, al * 0.7f, false);
    }
}
// card layout (card coordinates)
constexpr int kWs5dPlateY = 12, kWs5dPlateH = 38;          // the name plate (the online room's dark slanted label bar) above the info block
constexpr int kWs5dNameX = 24, kWs5dNameBase = 40;        // the name on it, whose ghost at its right end
constexpr float kWs5dBodySrc = 0.2f;                      // the Player Info card from under its gold header band (the plate replaces it)
constexpr int kWs5dInfoH = 186;                           // the info block's height (the Player Info card, its empty last stripe left out)
constexpr int kWs5dLabelY = 222, kWs5dPagesY = 330;                          // ORIGINAL PLAY's label bar (pl_ar_long_000) top
constexpr int kWs5dPortX = 14, kWs5dPortY = 70, kWs5dPortW = 146, kWs5dPortH = 98;   // the portrait frame, centred in the card's body
constexpr int kWs5dColX = 168, kWs5dColW = kWsCardW - kWs5dColX - 18;                   // Style and Level beside it
inline Pic paint_ws_card(const Set& S, const WsView& v)
{
    if (!ws_ok(S)) return Pic();
    const jpart::Art& a = *S.art; const jpart::MenuA& m = *S.menu; const Extra& e = S.extra; const WsArt& A = e.ws;
    const Ws5dWords W = ws5d_card_words(v);
    Canvas c; c.make(kWsCardW, kWsCardH);
    panel(c, a, 0, 0, kWsCardW, kWsCardH, 48, 1.0f);
    // the info block: the online Player Info card (else the pause panel's own band under the name)
    if (A.info_pl.ok()) {   // drawn whole down to its second stripe, then its foot (the gold rim) under it: no empty stripe row
        const float ih = float(A.info_pl.h), cut = ih * 0.78f, foot = ih * 0.07f, k = float(kWsInfoBW) / A.info_pl.w;
        const float y0 = float(kWs5dPlateY + kWs5dPlateH), src0 = ih * kWs5dBodySrc, top_h = float(kWsInfoBY + kWs5dInfoH) - foot * k - y0;
        c.image(A.info_pl, 0, src0, float(A.info_pl.w), cut - src0, kWsInfoBX, y0, kWsInfoBW, top_h, 1.0f);
        c.image(A.info_pl, 0, ih - foot, float(A.info_pl.w), foot, kWsInfoBX, y0 + top_h, kWsInfoBW, foot * k, 1.0f);
    }
    // the name plate: a dark slanted bar (no gold block), the name in the gold title face, whose ghost in small grey at its right end
    if (A.bar_long.ok()) c.image(A.bar_long, 0, 0, float(A.bar_long.w), float(A.bar_long.h), 10, float(kWs5dPlateY), kWsCardW - 20.0f, float(kWs5dPlateH), 1.0f);
    else band(c, a, 10, float(kWs5dPlateY), kWsCardW - 20.0f, float(kWs5dPlateH), 1.0f);
    if (m.gold_line.ok()) c.image(m.gold_line, 0, 0, float(m.gold_line.w), float(m.gold_line.h), 14, float(kWs5dPlateY + kWs5dPlateH) - 2, kWsCardW * 0.6f, 2, 0.9f);
    const float tabw = ws_tw(S, W.tab, 0.44f);
    ws_text_or(c, S, kWsCardW - 22.0f, float(kWs5dPlateY) + 15, W.tab, 0.44f, kWsInkGrey, 1.0f, 1.2f);
    {   const float maxw = kWsCardW - 22.0f - tabw - 16 - kWs5dNameX;   // the name stops short of the tab words
        std::string nm = ws_face_fit(S, W.name, 24, maxw);   // cut by the gold face's own width when it has the letters (it runs wider than SpFt)
        const jlface::Face& gf = S.faces->gold;
        if (gf.ok()) {
            const std::string full = nm;
            for (size_t n = full.size(); n > 1 && jlface::advance(gf, nm, 24 * 0.7f) > maxw; n--) nm = full.substr(0, n - 1) + "...";
        }
        face_say(c, S, &S.faces->gold, kWs5dNameX, kWs5dNameBase, nm, 24, maxw, 1.0f, false);
    }
    // the portrait in the gold slanted frame: the Character Select icon clipped to the frame's window, else the name's initials in the gold
    // face on the window's dark mask
    {   const float fx = kWs5dPortX, fy = kWs5dPortY, fw = kWs5dPortW, fh = kWs5dPortH;
        const auto pi = e.portrait.find(v.portrait);
        const bool pic = v.portrait >= 0 && pi != e.portrait.end() && pi->second.ok();
        float hx = fx + fw * 0.06f, hy = fy + fh * 0.08f, hw = fw * 0.76f, hh = fh * 0.86f;   // the window (measured from the frame when it has one)
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (A.waku_gold.ok() && ws5d_hole(A.waku_gold, &x0, &y0, &x1, &y1)) {
            const float kx = fw / A.waku_gold.w, ky = fh / A.waku_gold.h;
            hx = fx + (x0 - 2) * kx; hy = fy + (y0 - 2) * ky; hw = (x1 - x0 + 5) * kx; hh = (y1 - y0 + 5) * ky;
        }
        const int iw = std::max(1, int(std::lround(hw))), ih = std::max(1, int(std::lround(hh)));
        if (A.waku_mask.ok()) {
            c.image(A.waku_mask, 0, 0, float(A.waku_mask.w), float(A.waku_mask.h), hx, hy, float(iw), float(ih), 0.9f);
            if (A.info_pl.ok()) c.image(ws5d_masked(A.info_pl, A.waku_mask, iw, ih, 0.9f), hx, hy, float(iw), float(ih), 0.5f);   // the card's green glass inside
        } else panel(c, a, fx, fy, fw, fh, 24, 0.8f);
        if (pic) c.image(ws5d_masked(pi->second, A.waku_mask, iw, ih), hx, hy, float(iw), float(ih), 1.0f);
        else {
            const std::string ini = ws_initials(v.name);
            const jlface::Label L = jlface::render_fit(S.faces->gold, ini, 44, hw * 0.7f);
            const float cx = hx + hw * 0.42f, cy = hy + hh * 0.5f;
            if (L.ok()) c.image(L.img, cx - L.img.w * 0.5f, cy - L.img.h * 0.5f, float(L.img.w), float(L.img.h), 1.0f);
            else ws_text_oc(c, S, cx, cy + 16, ini, 1.5f, kWsInkGold, 1.0f, 2.5f);
        }
        if (A.waku_gold.ok()) c.image(A.waku_gold, fx, fy, fw, fh, 1.0f);
        else if (e.chip_frame.ok()) c.image(e.chip_frame, fx, fy, fw, fh, 1.0f);
    }
    // how it plays and how hard it is, beside the portrait (the block centred on it): each a small grey key over its value, one size for both
    {   const float x = kWs5dColX, w = float(kWs5dColW), ks = 0.5f, vs = 0.6f, kh = 21, lh = 21, gap = 10;
        const std::vector<std::string> st = W.style.empty() ? std::vector<std::string>() : ws_wrap(S, W.style, w, vs, 2);
        const float h = (st.empty() ? 0.0f : kh + lh * float(st.size()) + gap) + kh + lh;
        float base = kWs5dPortY + (kWs5dPortH - h) * 0.5f + 14.0f;
        if (!st.empty()) {
            ws_text_o(c, S, x, base, "Style", ks, kWsInkGrey, 1.0f, 1.2f);
            for (size_t k = 0; k < st.size(); k++) ws_text_o(c, S, x, base + kh + lh * float(k), st[k], vs, kWsInkAmber, 1.0f, 1.5f);
            base += kh + lh * float(st.size()) + gap;
        }
        ws_text_o(c, S, x, base, "Level", ks, kWsInkGrey, 1.0f, 1.2f);
        ws_text_o(c, S, x, base + kh, ws_fit(S, W.level, w, vs), vs, kWsInkWhite, 1.0f, 1.5f);
    }
    // ORIGINAL PLAY: the label on the game's dark slanted label bar, the share in the fight timer's gold digits; the gauge (fill, the 60 %
    // mark) is the caller's sprites at WsGeom.meter, the floor words under the mark
    ws_rule(c, S, 16, kWsInfoBY + kWs5dInfoH + 6.0f, kWsCardW - 32.0f, 0.8f);
    if (A.bar_long.ok()) c.image(A.bar_long, 0, 0, float(A.bar_long.w), float(A.bar_long.h), 12, float(kWs5dLabelY), 300, 30, 1.0f);
    face_say(c, S, &S.faces->off, kWsMeterX, kWs5dLabelY + 23.0f, W.label, 20, 220, 1.0f, false);
    ws_number(&c, S, A.time, A.time_ok(), ws_pct(v.still), kWsMeterX + kWsMeterW, kWs5dLabelY + 26.0f, 32, kWsInkGold, true, 1.0f, '.');
    ws_text_oc(c, S, kWsMeterX + float(kWsMeterW * kWsFloor), kWsMeterY + kWsMeterH + 15.0f, W.floor, 0.5f, kWsInkGrey, 1.0f, 1.4f);
    ws5d_pages(c, S, v, 12, float(kWs5dPagesY), kWsCardW - 24.0f, 50);
    return finish(c, kWsCardX, kWsCardY);
}
// ---- the right panel: rows (words, values, arrows), the "Your ghost here" block's words ---------------------------------------------------
// the value arrows: Options' yazirusi_000 (else Character Select's); one side dimmed (55 %) at the 60 % floor or the end
inline void ws_arrows(Canvas& c, const Set& S, float lx, float rx, float y, bool dim_l, bool dim_r)
{
    const jpart::MenuA& m = *S.menu; const Extra& e = S.extra;
    if (m.yaz.ok()) {
        const float ah = 26, aw = m.yaz.w * (ah / m.yaz.h);
        c.image(mirror_x(m.yaz), lx - aw, y + (kWsBandH - ah) * 0.5f, aw, ah, dim_l ? kWsDimAlpha : 1.0f);
        c.image(m.yaz, rx, y + (kWsBandH - ah) * 0.5f, aw, ah, dim_r ? kWsDimAlpha : 1.0f);
    } else if (e.arrows_ok()) {
        const float ah = 20, aw = e.arrow_r.w * (ah / e.arrow_r.h);
        c.image(e.arrow_l, lx - aw, y + (kWsBandH - ah) * 0.5f, aw, ah, dim_l ? kWsDimAlpha : 1.0f);
        c.image(e.arrow_r, rx, y + (kWsBandH - ah) * 0.5f, aw, ah, dim_r ? kWsDimAlpha : 1.0f);
    }
}
// One row's words, value and arrows at band top y (panel coordinates; the band itself is the panel's). The panel paints every row with it,
// paint_ws_sel_row the selected one again over the caller's cursor sprite.
// the floor's words beside the Original play row (the owner 2026-11-30: "Still you" is "Original play", its floor reads "min 60%")
inline constexpr const char* kWsFloorWords = "min 60%";
// Words fitted to a width: first shrunk (down to minsc), then cut with "..." only if still too long. *sc gets the scale used.
inline std::string ws_fit_shrink(const Set& S, const std::string& s, float w, float sc0, float minsc, float* sc)
{
    float k = sc0; const float tw = ws_tw(S, s, sc0);
    if (tw > w && tw > 0) k = std::max(minsc, sc0 * w / tw);
    *sc = k;
    return ws_fit(S, s, w, k);
}
constexpr int kWsSugX = 600;   // the suggestion column (panel x): the game's yellow arrow and the suggested step in gold, the same place on every row
// A label plate in the game's style: the online room's dark slanted label bar (else the pause panel's centre), the game's thin gold line
// above and below it, the words lettered on it (never a yellow fill). (x, y, w, h); align 0 left, 1 centre. Returns the width used.
inline float ws_plate(Canvas& c, const Set& S, float x, float y, float w, float h, const std::string& words, float sc, WsInk ink, float al, int align)
{
    const WsArt& A = S.extra.ws; const jpart::MenuA& m = *S.menu;
    if (A.bar_long.ok()) c.image(A.bar_long, 0, 0, float(A.bar_long.w) * 0.8f, float(A.bar_long.h), x, y, w, h, 0.95f * al);
    else c.image(S.art->pl[4], 0, 0, float(S.art->pl[4].w), float(S.art->pl[4].h), x, y, w, h, 0.9f * al);
    if (m.gold_line.ok()) {
        c.image(m.gold_line, 0, 0, float(m.gold_line.w), float(m.gold_line.h), x + 2, y - 1, w - 10, 3, al);
        c.image(m.gold_line, 0, 0, float(m.gold_line.w), float(m.gold_line.h), x + 2, y + h - 2, w - 10, 3, al);
    }
    float k = sc; const std::string t = ws_fit_shrink(S, words, std::max(10.0f, w - 20), sc, sc * 0.62f, &k); sc = k;
    const float base = y + h * 0.5f + (S.art->font.cap > 0 ? S.art->font.cap * sc * 0.5f : 6.0f);
    if (align == 1) ws_text_oc(c, S, x + w * 0.5f, base, t, sc, ink, al, 1.6f);
    else ws_text_o(c, S, x + 10, base, t, sc, ink, al, 1.5f);
    return w;
}
inline void ws_paint_row(Canvas& c, const Set& S, const WsRow& r, float y, bool dim)
{
    const jpart::Art& a = *S.art; const jpart::MenuA& m = *S.menu;
    const float W = kWsPanW, dal = dim ? kWsDimAlpha : 1.0f;
    const bool on = r.sel && !dim;
    const WsTone lt = r.dim || r.kind == 3 ? kWsDim : on ? kWsWhite : kWsGrey;
    const float lw = float(kWsLabelW);
    {   float k = kWsRowSc; const std::string l = ws_fit_shrink(S, r.label, lw, kWsRowSc, 0.6f, &k);
        ws_text_o(c, S, kWsLabelX, y + 27, l, k, ws_ink(lt), dal, 1.6f); }
    if (r.type == 1) {   // a slider: the strip's place stays free (the chevron sprites); the arrows either side; the value words after
        const float sl = kWsStripX, sr = kWsStripX + 6.0f * kWsSlotPitch + kWsSlotW;
        if (on) ws_arrows(c, S, sl - 6, sr + 6, y, r.floor_lo || r.step <= -3, r.floor_hi || r.step >= 3);
        // the step, then the suggestion as a small gold tag ("+1  (Suggested +2)" -> "+1" [SUGGESTED +2]; "+2  Suggested" -> "+2" [SUGGESTED])
        std::string main = r.value, tag;
        const size_t sp = r.value.find("  ");
        if (sp != std::string::npos) {
            main = r.value.substr(0, sp); tag = r.value.substr(sp + 2);
            if (!tag.empty() && tag.front() == '(') tag.erase(0, 1);
            if (!tag.empty() && tag.back() == ')') tag.pop_back();
        }
        float k = kWsValSc; const std::string mv = ws_fit_shrink(S, main, float(kWsSugX - kWsValX - 12), kWsValSc, 0.55f, &k);
        ws_text_o(c, S, kWsValX, y + 26, mv, k, ws_ink(r.dim ? kWsDim : on ? kWsWhite : kWsGrey), dal, 1.6f);
        if (!tag.empty()) {   // the suggestion column (header "Suggested" over it): the game's yellow arrow, then the suggested step in gold
            const size_t q = tag.find_first_of("+-0123456789");   // "Suggested +2" -> "+2"; "Suggested" (already there) -> the step itself
            const std::string st = q != std::string::npos ? tag.substr(q) : main;
            const Extra& e = S.extra;
            float x = kWsSugX;
            if (e.arrow_r.ok()) { const float ah = 16, aw = e.arrow_r.w * (ah / e.arrow_r.h); c.image(e.arrow_r, x, y + (kWsBandH - ah) * 0.5f, aw, ah, dal); x += aw + 8; }
            const bool here = q == std::string::npos;   // at the suggestion: the step in bright gold
            float k2 = 0.8f; const std::string sv = ws_fit_shrink(S, st, W - 30 - x, 0.8f, 0.55f, &k2);
            ws_text_o(c, S, x, y + 27, sv, k2, here ? kWsInkGold : kWsInkAmber, dal, 1.8f);
        }
        return;
    }
    // every other row's value sits in the strip's column (x kWsStripX), so the values line up with the sliders' chevrons:
    //   a choice (Style, the preview situation): its name on a plate the strip's width, the value arrows at the sliders' arrow places
    //   (dim when the row is not selected: still a choice); Original play: its share in the timer's gold digits and "min 60%" after it;
    //   an action: Cross and its word when selected; locked: the padlock and the reason
    const float sx = kWsStripX, sw = 6.0f * kWsSlotPitch + kWsSlotW;
    const WsArt& A = S.extra.ws;
    if (r.kind == 0) {
        ws_plate(c, S, sx, y + 5, sw, kWsBandH - 10.0f, r.value, 0.7f, ws_ink(r.dim ? kWsDim : on ? kWsWhite : kWsGrey), dal, 1);
        ws_arrows(c, S, sx - 6, sx + sw + 6, y, !on || r.floor_lo, !on || r.floor_hi);
        return;
    }
    const float vmax = W - 30 - sx;
    if (r.kind == 1) {
        const bool cross = on && !r.dim && a.pad[jpart::PG_CROSS].ok();
        const std::string val = ws_fit(S, r.value, vmax - (cross ? 34.0f : 0.0f), kWsValSc);
        if (cross) { c.image(a.pad[jpart::PG_CROSS], sx, y + 6, 26, 26, 1.0f); ws_text_o(c, S, sx + 32, y + 26, val, kWsValSc, kWsInkWhite, 1.0f, 1.6f); }
        else ws_text_o(c, S, sx, y + 26, val, kWsValSc, ws_ink(on ? kWsGrey : kWsDim), dal, 1.6f);
        return;
    }
    if (r.kind == 3) {
        if (m.locked.ok()) c.image(m.locked, sx, y + 5, 24, 27, dal);
        ws_text_o(c, S, sx + 32, y + 26, ws_fit(S, r.value, vmax - 32, kWsValSc), kWsValSc, kWsInkDim, dal, 1.6f);
        return;
    }
    const bool still = r.type == 2 && r.meter >= 0;
    if (still) {
        // lane 5's value "86%  min 60%": the share in the gold digits, the floor note after it small and dim (no note: kWsFloorWords);
        // words that are not a share are lettered and fitted
        const size_t sp = r.value.find("  ");
        const std::string nv = sp == std::string::npos ? r.value : r.value.substr(0, sp);
        const std::string note = sp == std::string::npos ? std::string(kWsFloorWords) : r.value.substr(sp + 2);
        const bool num = !nv.empty() && nv.size() <= 8 && nv.find_first_not_of("0123456789.% ") == std::string::npos;
        const float fw = ws_tw(S, note, 0.5f) + 14;
        float w;
        if (num) w = ws_number(&c, S, A.time, A.time_ok(), nv, sx, y + 30, 30, kWsInkGold, false, dal, '.');
        else { const std::string t = ws_fit(S, nv, vmax - fw, kWsValSc); ws_text_o(c, S, sx, y + 26, t, kWsValSc, kWsInkGold, dal, 1.6f); w = ws_tw(S, t, kWsValSc); }
        ws_text_o(c, S, sx + w + 14, y + 25, ws_fit(S, note, std::max(20.0f, vmax - w - 14), 0.5f), 0.5f, kWsInkGrey, dal, 1.5f);
        return;
    }
    ws_text_o(c, S, sx, y + 26, ws_fit(S, r.value, vmax, kWsValSc), kWsValSc, ws_ink(r.dim ? kWsDim : on ? kWsWhite : kWsGrey), dal, 1.6f);
}
inline Pic paint_ws_panel(const Set& S, const WsView& v)
{
    if (!ws_ok(S)) return Pic();
    const jpart::Art& a = *S.art; const jpart::MenuA& m = *S.menu; const Extra& e = S.extra;
    const bool dim = v.focus != 1;
    const float W = kWsPanW, H = kWsPanH, dal = dim ? kWsDimAlpha : 1.0f;
    Canvas c; c.make(kWsPanW, kWsPanH);
    panel(c, a, 0, 0, W, H, 48, dim ? 0.7f : 1.0f);
    if (m.deco.ok()) c.image(m.deco, W - 70, 4, 64, 64, 0.8f);
    if (S.extra.ws.bar_long.ok()) c.image(S.extra.ws.bar_long, 0, 0, float(S.extra.ws.bar_long.w), float(S.extra.ws.bar_long.h), 14, 14, 360, 36, dim ? 0.7f : 1.0f);
    face_say(c, S, &S.faces->off, 30, 44, ws_face_fit(S, v.rtitle, 24, 300), 24, 300, dim ? 0.75f : 1.0f, false);
    {   // "Suggested" directly over its column: just above the first visible slider row that has a suggestion
        const int vis0 = ws_visible_rows(v);
        for (int k = 0; k < vis0 && v.scroll + k < int(v.rows.size()); k++) {
            const WsRow& r = v.rows[size_t(v.scroll + k)];
            if (r.type != 1 || r.value.find("  ") == std::string::npos) continue;
            const float ty = float(kWsRowY + k * kWsRowPitch);
            ws_text_o(c, S, kWsSugX, ty - (k == 0 ? -12.0f : 3.0f), "SUGGESTED", 0.44f, kWsInkGrey, dim ? kWsDimAlpha : 1.0f, 1.4f);
            break;
        }
    }
    ws_rule(c, S, 22, 54, W - 44, dim ? 0.6f : 0.9f);
    const int vis = ws_visible_rows(v), n = int(v.rows.size());
    for (int k = 0; k < vis && v.scroll + k < n; k++) {
        const WsRow& r = v.rows[size_t(v.scroll + k)];
        const float y = float(kWsRowY + k * kWsRowPitch);
        band(c, a, 18, y, W - 36, kWsBandH, dim ? 0.5f : 1.0f);   // the cursor sweep is the caller's sprite (it grows)
        ws_paint_row(c, S, r, y, dim);
    }
    if (e.arrows_ok()) {   // more rows above / below
        const float ax = W - 44.0f, aw = 21, ah = e.arrow_up.h * (aw / e.arrow_up.w);
        if (v.scroll > 0) c.image(e.arrow_up, ax, kWsRowY - ah - 2, aw, ah, dim ? 0.5f : 1.0f);
        if (v.scroll + vis < n) c.image(e.arrow_dn, ax, kWsRowY + vis * kWsRowPitch - 6.0f, aw, ah, dim ? 0.5f : 1.0f);
    }
    if (v.show_bars) {   // "Move odds": the heading on the online room's dark label bar with the column heads NOW / AFTER EDITS on its line;
                         // the situation as its subhead (amber, the panel's width: the longest line the model makes fits, ws_sit_fits); per move
                         // its words, its fight-HUD gauge (the caller's sprites at WsGeom.bar: base, cyan now, yellow after), the share now in the
                         // Results' chrome digits, the arrow, the share after the edits in the timer's gold digits
        const WsArt& A = S.extra.ws;
        const float by = float(ws_bars_top());
        ws_rule(c, S, 22, by, W - 44, dim ? 0.6f : 0.8f);
        if (A.bar_long.ok()) c.image(A.bar_long, 0, 0, float(A.bar_long.w), float(A.bar_long.h), 18, by + 5, 200, 28, dal);
        face_say(c, S, &S.faces->off, 30, by + 28, "Move odds", 20, 170, dal, false);
        const float cn = kWsBarX + kWsBarW + 16.0f;   // the NOW column's left
        const float ca = cn + 78;                     // the AFTER EDITS column's left (past the arrow)
        auto head = [&](float x, const Image& g, const char* word, WsInk ink) {
            if (g.ok()) c.image(g, 0, 0, float(g.w), float(g.h), x, by + 16, 18, 10, dal);
            ws_text_o(c, S, x + (g.ok() ? 22.0f : 0.0f), by + 26, word, 0.46f, ink, dal, 1.4f);
        };
        head(cn, A.st_cyan.ok() ? A.st_cyan : A.g_cyan, "NOW", kWsInkGrey); head(ca, A.st_gold.ok() ? A.st_gold : A.g_gold, "AFTER EDITS", kWsInkGold);
        {   float k = kWsSitSc; const std::string sit = ws_fit_shrink(S, v.bars.ok ? v.bars.situation : std::string("No preview yet"), float(kWsPanW - 30 - kWsSitX) - 20, kWsSitSc, kWsSitSc * 0.62f, &k);
            ws_text_o(c, S, kWsSitX + 4, by + 50, sit, k, v.bars.ok ? kWsInkAmber : kWsInkDim, dal, 1.5f); }
        if (v.bars.ok) for (int i = 0; i < v.bars.n && i < 3; i++) {
            const float ry = by + kWsBarDY + i * kWsBarPitch;   // the bar's top (WsGeom.bar)
            float k = 0.66f; const std::string wd = ws_fit_shrink(S, v.bars.words[i], kWsBarX - kWsLabelX - 16.0f, 0.66f, 0.52f, &k);
            ws_text_o(c, S, kWsLabelX, ry + 16, wd, k, kWsInkWhite, dal, 1.6f);
            ws_number(&c, S, A.num_s, A.num_ok(), ws_pct(v.bars.plain[i]), cn, ry + 19, 22, kWsInkGrey, false, dal);
            if (S.extra.arrow_r.ok()) { const float ah = 14, aw = S.extra.arrow_r.w * (ah / S.extra.arrow_r.h); c.image(S.extra.arrow_r, ca - aw - 8, ry + 3, aw, ah, dal); }
            ws_number(&c, S, A.time, A.time_ok(), ws_pct(v.bars.edited[i]), ca, ry + 20, 24, kWsInkGold, false, dal, '.');
        }
    }
    return finish(c, kWsPanX, kWsPanY);
}
// The selected row's words, value and arrows on a clear background, at the row's place on the screen: the caller blits it after the cursor
// sweep sprite (which would otherwise cover them). Repaint it when key_panel() moves. Empty: no row selected, or the rows not in use.
inline Pic paint_ws_sel_row(const Set& S, const WsView& v)
{
    if (!ws_ok(S) || v.focus != 1) return Pic();
    const int vis = ws_visible_rows(v), n = int(v.rows.size());
    for (int k = 0; k < vis && v.scroll + k < n; k++) {
        const WsRow& r = v.rows[size_t(v.scroll + k)];
        if (!r.sel) continue;
        const int y = kWsRowY + k * kWsRowPitch;
        Canvas c; c.make(kWsPanW, kWsBandH);
        ws_paint_row(c, S, r, 0, false);
        return finish(c, kWsPanX, kWsPanY + y);
    }
    return Pic();
}
// ---- the scalers (the dialog's scale-in, the card flip): a copy resampled about the picture's centre -----------------------------------
inline Pic ws_scale(const Pic& p, float kx, float ky)
{
    Pic o; o.x = p.x; o.y = p.y;
    if (p.w <= 0 || p.h <= 0 || p.px.size() != size_t(p.w) * p.h * 4) return o;
    const int w = int(std::lround(p.w * std::max(kx, 0.0f))), h = int(std::lround(p.h * std::max(ky, 0.0f)));
    if (w <= 0 || h <= 0) { o.x = p.x + p.w / 2; o.y = p.y + p.h / 2; return o; }   // w 0: nothing to show
    if (w == p.w && h == p.h) return p;
    Canvas c; c.make(w, h);
    c.image(ws_image(p), 0, 0, float(p.w), float(p.h), 0, 0, float(w), float(h), 1.0f);
    return finish(c, p.x + (p.w - w) / 2, p.y + (p.h - h) / 2);
}
inline Pic scale_pic(const Pic& p, float k) { return ws_scale(p, k, k); }      // a copy scaled by k about its centre (the dialog's scale-in)
inline Pic scale_pic_x(const Pic& p, float k) { return ws_scale(p, k, 1.0f); } // scaled in X only about its centre (the card flip)
// ---- lane 5c: the dialog (Why? card, "Coming next", the 4-step guided setup), the help bar, the guide strip and the toast -------------
// Design 10 / 10A.2 / 10A.3 / 7.6-7.9. Every picture is the game's own: the general dialog hanyou_window with its halftone ef_000 and swirl
// fire_000, the Main Menu's title slab main_title_bar_000 under each heading (words in the game's gold title face), pause-panel sub-frames,
// the Options gauge grade_ar_000 / 001 seated in the pause row band, Options' value arrow and chevrons level_001..008, the guide-strip
// plates main_guide_000..002 as the action buttons (glyph + dark words, as the game's own legends), the help bar main_pl_000 between gold
// lines, the notice window save_load_pl_*, the pad glyphs. Words are SpFt lettered like the game's titles (two-tone fill, dark rim, drop;
// owner 2026-11-30: no yellow highlight behind words, no basic text). Motion is the caller's (scale-in, slide) except what `count` drives:
// the big numbers count up and the gauges fill (Why? card), the step chevron lights and the title slab slides in (setup). Same count = same picture.
// The owner 2026-11-30 "i dont want the win vs loss data on the ghost showing": every word these painters draw passes ws5c_no_record
// (a count of wins / losses becomes "your stronger / tougher matches", a W-L record goes), on top of jgt::no_record in the model.
// Test hook: words drawn (a host test sets this to collect every string the four painters put on screen; nullptr in the game)
inline std::vector<std::string>*& ws5c_sink() { static thread_local std::vector<std::string>* p = nullptr; return p; }
inline std::string ws5c_lower(std::string s) { for (char& ch : s) if (ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a'); return s; }
inline bool ws5c_digits(const std::string& s) { if (s.empty()) return false; for (char ch : s) if (ch < '0' || ch > '9') return false; return true; }
// "your 4 wins" -> "your stronger matches", "3 losses" -> "your tougher matches", "won 4" -> "won", "3W 2L" / "3-2 record" / "W-L" -> gone;
// the model's "the matches you won / lost" -> "your stronger / tougher matches" (owner 2026-11-30: no win vs loss data on the ghost)
inline std::string ws5c_no_record(const std::string& in)
{
    std::vector<std::string> w; std::string cur;
    for (char ch : in) { if (ch == ' ') { w.push_back(cur); cur.clear(); } else cur += ch; }
    w.push_back(cur);
    auto core = [](const std::string& t) { size_t e = t.size(); while (e > 0 && std::string(".,;:!?)").find(t[e - 1]) != std::string::npos) e--; return t.substr(0, e); };
    auto tail = [&core](const std::string& t) { return t.substr(core(t).size()); };
    auto wl = [](const std::string& t, bool* win) {   // "3W", "2L", "3W-2L", "3-2", "W-L", "W/L"
        const std::string l = ws5c_lower(t);
        if (l == "w-l" || l == "w/l" || l == "win/loss" || l == "win-loss" || l == "win/lose") return true;
        size_t i = 0, dg = 0; while (i < l.size() && l[i] >= '0' && l[i] <= '9') { i++; dg++; }
        if (dg && i < l.size() && (l[i] == 'w' || l[i] == 'l')) { if (win) *win = l[i] == 'w'; i++; if (i == l.size()) return true; }
        else if (!dg) return false;
        if (i < l.size() && (l[i] == '-' || l[i] == '/')) { i++; size_t d2 = 0; while (i < l.size() && l[i] >= '0' && l[i] <= '9') { i++; d2++; } if (i < l.size() && (l[i] == 'l' || l[i] == 'w')) i++; return d2 > 0 && i == l.size(); }
        return false;
    };
    std::vector<std::string> o;
    for (size_t i = 0; i < w.size(); i++) {
        const std::string c = core(w[i]), lc = ws5c_lower(c);
        const std::string nx = i + 1 < w.size() ? ws5c_lower(core(w[i + 1])) : std::string();
        if (ws5c_digits(c) && (nx == "win" || nx == "wins" || nx == "victory" || nx == "victories" || nx == "loss" || nx == "losses" || nx == "defeat" || nx == "defeats")) {
            const bool won = nx[0] == 'w' || nx[0] == 'v';
            if (!o.empty() && (ws5c_lower(o.back()) == "your" || ws5c_lower(o.back()) == "the")) o.back() = o.back()[0] == 'Y' || o.back()[0] == 'T' ? "Your" : "your";
            else o.push_back(o.empty() ? "Your" : "your");
            o.push_back(won ? "stronger" : "tougher"); o.push_back("matches" + tail(w[i + 1]));
            i++; continue;
        }
        if ((lc == "won" || lc == "lost") && i + 1 < w.size() && ws5c_digits(core(w[i + 1]))) {   // "you won 4 (of 9)" -> "you won"
            o.push_back(c + tail(w[i + 1])); i++;
            if (i + 2 < w.size() && ws5c_lower(w[i + 1]) == "of" && ws5c_digits(core(w[i + 2]))) i += 2;
            continue;
        }
        if (wl(c, nullptr)) {   // a W-L record token, and a following "record"
            if (i + 1 < w.size() && nx == "record") i++;
            if (!o.empty() && (ws5c_lower(o.back()) == "record:" || ws5c_lower(o.back()) == "record")) o.pop_back();
            continue;
        }
        o.push_back(w[i]);
    }
    std::string r;
    for (const std::string& t : o) { if (t.empty()) continue; if (!r.empty()) r += ' '; r += t; }
    static const char* const ph[][2] = { { "The matches you won", "Your stronger matches" }, { "the matches you won", "your stronger matches" },
                                         { "The matches you lost", "Your tougher matches" }, { "the matches you lost", "your tougher matches" },
                                         { "matches you won", "stronger matches" }, { "matches you lost", "tougher matches" } };
    for (const auto& p : ph) for (size_t at; (at = r.find(p[0])) != std::string::npos;) r.replace(at, std::strlen(p[0]), p[1]);
    // the spaces at either end are kept (a line drawn in pieces)
    const size_t lead = in.find_first_not_of(' '), trail = in.find_last_not_of(' ');
    if (lead == std::string::npos) return in;
    return in.substr(0, lead) + r + in.substr(trail + 1);
}
// a picture's fingerprint for the kept layers' keys (a pointer alone can be reused by another set of pictures at the same address)
inline std::string ws5c_fp(const Image& im)
{
    uint32_t h = 2166136261u;
    const size_t n = im.px.size(), step = n > 4096 ? n / 1024 : 1;
    for (size_t i = 0; i < n; i += step) { h ^= im.px[i]; h *= 16777619u; }
    return std::to_string(im.w) + "x" + std::to_string(im.h) + ":" + std::to_string(h) + ";";
}
// SpFt through the scrub and the test hook
inline void ws5c_say(Canvas& c, const Set& S, float x, float base, const std::string& s, float sc, WsTone t, float al = 1.0f, bool drop = false)
{
    const std::string w = ws5c_no_record(s);
    if (ws5c_sink()) ws5c_sink()->push_back(w);
    ws_text(c, S, x, base, w, sc, t, al, drop);
}
inline void ws5c_face(Canvas& c, const Set& S, const jlface::Face* f, float x, float base, const std::string& s, float cap, float maxw, float al, bool dark)
{
    const std::string w = ws5c_no_record(s);
    if (ws5c_sink()) ws5c_sink()->push_back(w);
    face_say(c, S, f, x, base, w, cap, maxw, al, dark);
}
// The game's menu lettering on SpFt (owner 2026-11-30: "the text looking so basic"): a two-tone fill (light at the cap line, deeper at the
// base line), a dark rim and a soft drop, as the game's own title plates and gauge numbers are set. Each set line is kept (a count-up
// frame re-sets only the number that moved); the layer is premultiplied and blitted with its pad so the rim and drop are never cut.
struct Ws5cInk { WsTone top, bot, rim; float rim_px, drop, slant = 0; };   // slant: the italic lean of the game's titles (tan)
constexpr Ws5cInk kWs5cWhite{ { 255, 255, 255 }, { 208, 212, 222 }, { 10, 10, 14 }, 2.0f, 3.0f };
constexpr Ws5cInk kWs5cBody{ { 255, 251, 240 }, { 236, 228, 210 }, { 8, 6, 4 }, 1.4f, 2.0f };         // menu body: warm white, a soft rim
constexpr Ws5cInk kWs5cAccent{ { 255, 236, 140 }, { 255, 196, 60 }, { 30, 14, 0 }, 1.4f, 2.0f };     // the key words of a body line (game gold)
constexpr Ws5cInk kWs5cGold{ { 255, 240, 150 }, { 238, 150, 22 }, { 56, 22, 0 }, 2.5f, 3.0f };
constexpr Ws5cInk kWs5cTitle{ { 255, 244, 170 }, { 236, 140, 16 }, { 46, 16, 0 }, 2.6f, 3.0f, 0.2f }; // headings: gold, rimmed, leaning
constexpr Ws5cInk kWs5cGrey{ { 222, 222, 228 }, { 168, 170, 180 }, { 10, 10, 14 }, 1.5f, 2.0f };
constexpr Ws5cInk kWs5cAmber{ { 255, 226, 110 }, { 255, 170, 20 }, { 40, 16, 0 }, 2.0f, 3.0f };
struct Ws5cLayer { int w = 0, h = 0, pad = 0; float lb = 0, tw = 0; std::vector<float> px; };   // premultiplied RGBA; lb = base line in the layer
inline const Ws5cLayer& ws5c_layer(const Set& S, const std::string& s, float sc, const Ws5cInk& k)
{
    static thread_local std::map<std::string, Ws5cLayer> memo;
    const jpart::Font& F = S.art->font;
    std::string key = ws5c_fp(F.atlas) + "|" + std::to_string(int(sc * 1000)) + "|" + std::to_string(k.top.r) + std::to_string(k.top.g) + std::to_string(k.bot.g) +
                      std::to_string(k.bot.b) + std::to_string(k.rim.r) + std::to_string(int(k.rim_px * 10)) + std::to_string(int(k.slant * 100)) + "|" + s;
    const auto it = memo.find(key);
    if (it != memo.end()) return it->second;
    if (memo.size() > 160) memo.clear();
    Ws5cLayer L;
    L.tw = F.width(s, sc);
    const float lean = k.slant * F.cap * sc;
    L.pad = int(std::ceil(k.rim_px + k.drop)) + 2;
    L.w = int(std::ceil(L.tw + lean)) + 2 * L.pad; L.h = int(std::ceil(F.line * sc)) + 2 * L.pad;
    L.lb = L.pad + F.base * sc;
    Canvas t; t.make(L.w, L.h);
    t.text(F, float(L.pad), L.lb, s, sc, 255, 255, 255, 1.0f);
    const int W = t.w, H = t.h;
    std::vector<float> cov(size_t(W) * H, 0.0f), rim(size_t(W) * H, 0.0f);
    for (int y = 0; y < H; y++) {   // the lean: rows above the base line move right (sheared, linear between columns)
        const float sh = k.slant * (L.lb - y - 0.5f);
        for (int x = 0; x < W; x++) {
            const float sx = x - sh; const int ix = int(std::floor(sx)); const float fx = sx - ix;
            auto at = [&](int xx) { return (xx < 0 || xx >= W) ? 0.0f : std::min(1.0f, t.c[(size_t(y) * W + xx) * 4 + 3]); };
            cov[size_t(y) * W + x] = k.slant == 0 ? at(x) : at(ix) * (1 - fx) + at(ix + 1) * fx;
        }
    }
    const int R = int(std::ceil(k.rim_px));
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float best = 0;
        for (int dy = -R; dy <= R && best < 1.0f; dy++) for (int dx = -R; dx <= R; dx++) {
            const int xx = x + dx, yy = y + dy; if (xx < 0 || yy < 0 || xx >= W || yy >= H) continue;
            const float v = cov[size_t(yy) * W + xx]; if (v <= best) continue;
            best = std::max(best, v * std::clamp(k.rim_px + 0.5f - std::sqrt(float(dx * dx + dy * dy)), 0.0f, 1.0f));
        }
        rim[size_t(y) * W + x] = best;
    }
    L.px.assign(size_t(W) * H * 4, 0.0f);
    auto over = [&](int x, int y, float r, float g, float b, float a) {
        float* d = &L.px[(size_t(y) * W + x) * 4]; const float q = 1 - std::min(a, 1.0f);
        d[0] = r + d[0] * q; d[1] = g + d[1] * q; d[2] = b + d[2] * q; d[3] = std::min(a, 1.0f) + d[3] * q;
    };
    const float cap_top = L.lb - F.cap * sc, cap_h = std::max(1.0f, F.cap * sc);
    const int dd = int(std::lround(k.drop));
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const int sx = x - 1, sy = y - dd;
        const float sh = (sx >= 0 && sy >= 0) ? rim[size_t(sy) * W + sx] * 0.45f : 0.0f;   // the soft drop
        if (sh > 0) over(x, y, 0, 0, 0, sh);
        const float r = rim[size_t(y) * W + x];
        if (r > 0) over(x, y, k.rim.r / 255.0f * r, k.rim.g / 255.0f * r, k.rim.b / 255.0f * r, r);
        const float b = cov[size_t(y) * W + x];
        if (b > 0) {
            const float g = std::clamp((y + 0.5f - cap_top) / cap_h, 0.0f, 1.0f);
            const float cr = ws_lerp(k.top.r, k.bot.r, g) / 255.0f, cg = ws_lerp(k.top.g, k.bot.g, g) / 255.0f, cb = ws_lerp(k.top.b, k.bot.b, g) / 255.0f;
            over(x, y, cr * b, cg * b, cb * b, b);
        }
    }
    return memo[key] = std::move(L);
}
// draws `s` lettered at (x, base line); returns its advance
inline float ws5c_ink(Canvas& c, const Set& S, float x, float base, const std::string& s_in, float sc, const Ws5cInk& k, float al = 1.0f)
{
    const std::string s = ws5c_no_record(s_in);
    if (ws5c_sink()) ws5c_sink()->push_back(s);
    if (s.empty() || !S.art || !S.art->font.ok()) return 0;
    const Ws5cLayer& L = ws5c_layer(S, s, sc, k);
    const int ox = int(std::lround(x)) - L.pad, oy = int(std::lround(base - L.lb));
    for (int y = 0; y < L.h; y++) for (int xx = 0; xx < L.w; xx++) {
        const float* p = &L.px[(size_t(y) * L.w + xx) * 4];
        if (p[3] > 0) c.over(ox + xx, oy + y, p[0] * al, p[1] * al, p[2] * al, p[3] * al);
    }
    return L.tw;
}
inline float ws5c_ink_r(Canvas& c, const Set& S, float rx, float base, const std::string& s, float sc, const Ws5cInk& k, float al = 1.0f)
{ return ws5c_ink(c, S, rx - ws_tw(S, ws5c_no_record(s), sc), base, s, sc, k, al); }
// ---- glyphs: WsKey.glyph 0 Cross, 1 Circle, 2 Up / Down, 3 Left / Right, 4 Square, 5 Triangle, 6 Select, 7 L1 / R1, 8 Start
struct Ws5cGlyph { const Image* a = nullptr; const Image* b = nullptr; bool overlay = false; std::string pre; };   // pre: words before (L1 missing)
inline Ws5cGlyph ws5c_glyph(const Set& S, int g)
{
    Ws5cGlyph o; const jpart::Art& a = *S.art; const Extra& e = S.extra;
    auto ok = [](const Image& i) { return i.ok() ? &i : nullptr; };
    switch (g) {
    case 0: o.a = ok(a.pad[jpart::PG_CROSS]); break;
    case 1: o.a = ok(a.pad[jpart::PG_CIRCLE]); break;
    case 2: o.a = ok(a.pad[jpart::PG_UP]); o.b = ok(a.pad[jpart::PG_DOWN]); o.overlay = true; break;     // one D-pad, both arms lit
    case 3: o.a = ok(a.pad[jpart::PG_LEFT]); o.b = ok(a.pad[jpart::PG_RIGHT]); o.overlay = true; break;
    case 4: o.a = ok(e.btn_square); break;
    case 5: o.a = ok(e.btn_triangle); break;
    case 6: o.a = ok(e.btn_select); break;
    case 7: o.a = ok(e.btn_l1); o.b = ok(e.btn_r1); if (!o.a) { o.a = o.b; o.b = nullptr; o.pre = "L1 /"; } break;
    case 8: o.a = ok(e.btn_start); break;
    case 9: o.a = ok(e.btn_l1); if (!o.a) o.pre = "L1"; break;   // help words: L1 alone
    case 10: o.a = ok(e.btn_r1); break;                              // R1 alone
    case 11: o.a = ok(e.w5c.hatena); if (!o.a) o.pre = "Why?"; break;   // the help line's "Why?": the online lobby's chrome "?"
    default: break;
    }
    if (!o.a && o.b) { o.a = o.b; o.b = nullptr; }
    return o;
}
inline float ws5c_gw(const Image* i, float h) { return i ? h * float(i->w) / float(std::max(1, i->h)) : 0.0f; }
// the glyph's width at height h (two glyphs side by side with a small gap; a D-pad pair overlaid)
inline float ws5c_glyph_w(const Set& S, const Ws5cGlyph& g, float h, float sc)
{
    float w = g.pre.empty() ? 0.0f : ws_tw(S, g.pre, sc) + 4;
    if (g.overlay || !g.b) return w + std::max(ws5c_gw(g.a, h), ws5c_gw(g.b, h));
    return w + ws5c_gw(g.a, h) + 3 + ws5c_gw(g.b, h);
}
// draws it with its top at y; returns the x after it
inline float ws5c_glyph_draw(Canvas& c, const Set& S, const Ws5cGlyph& g, float x, float y, float h, float sc, WsTone pre_tone, float al)
{
    if (!g.pre.empty()) { ws5c_say(c, S, x, y + h * 0.5f + 16 * sc * 0.5f, g.pre, sc, pre_tone, al); x += ws_tw(S, g.pre, sc) + 4; }
    if (g.overlay || !g.b) {
        const float w = std::max(ws5c_gw(g.a, h), ws5c_gw(g.b, h));
        if (g.a) c.image(*g.a, x + (w - ws5c_gw(g.a, h)) * 0.5f, y, ws5c_gw(g.a, h), h, al);
        if (g.b) c.image(*g.b, x + (w - ws5c_gw(g.b, h)) * 0.5f, y, ws5c_gw(g.b, h), h, al);
        return x + w;
    }
    c.image(*g.a, x, y, ws5c_gw(g.a, h), h, al); x += ws5c_gw(g.a, h) + 3;
    c.image(*g.b, x, y, ws5c_gw(g.b, h), h, al);
    return x + ws5c_gw(g.b, h);
}
// a button named in words ("Triangle: Why?", "Select + Triangle") -> its glyph id, else -1
inline int ws5c_button_word(const std::string& w)
{
    static const char* const n[] = { "Cross", "Circle", "Up/Down", "Left/Right", "Square", "Triangle", "Select", "L1/R1", "Start" };
    for (int i = 0; i < 9; i++) if (w == n[i]) return i;
    if (w == "Up" || w == "Down") return 2;
    if (w == "Left" || w == "Right") return 3;
    if (w == "L1") return 9;
    if (w == "R1") return 10;
    return -1;
}
// ---- the help bar: a line of words and inline glyphs, fitted without cutting (design 7.6.6: 90 letters) --------------------------------
struct Ws5cUnit { std::string s; int glyph = -1; };   // a word (its trailing space implied) or a glyph
struct Ws5cHelp { float sc = 0.86f; std::vector<std::vector<Ws5cUnit>> lines; std::vector<float> width; bool warn = false; };
constexpr float kWs5cHelpX = 72, kWs5cHelpW = 1280 - 72 - 60;
inline float ws5c_unit_w(const Set& S, const Ws5cUnit& u, float sc)
{
    if (u.glyph >= 0) return ws5c_glyph_w(S, ws5c_glyph(S, u.glyph), 30 * sc, sc);
    return ws_tw(S, u.s, sc);
}
inline std::vector<Ws5cUnit> ws5c_units(const std::string& line)
{
    std::vector<std::string> w; std::string cur;
    for (char ch : line) { if (ch == ' ') { if (!cur.empty()) w.push_back(cur); cur.clear(); } else cur += ch; }
    if (!cur.empty()) w.push_back(cur);
    std::vector<Ws5cUnit> u;
    for (size_t i = 0; i < w.size(); i++) {
        std::string t = w[i]; const bool colon = t.size() > 1 && t.back() == ':';
        const std::string b = colon ? t.substr(0, t.size() - 1) : t;
        const int g = ws5c_button_word(b);
        const bool plus = (i + 1 < w.size() && w[i + 1] == "+") || (i > 0 && w[i - 1] == "+");
        if (g >= 0 && (colon || plus) && b != "Up" && b != "Down" && b != "Left" && b != "Right") { u.push_back({ "", g }); continue; }
        if (t == "Why?" && !u.empty() && u.back().glyph == 5) { u.push_back({ "", 11 }); continue; }   // Triangle: Why? -> the glyph and the "?" mark
        u.push_back({ t, -1 });
    }
    return u;
}
inline Ws5cHelp ws5c_help_layout(const Set& S, const std::string& help_in)
{
    Ws5cHelp h;
    const std::string help = ws5c_no_record(help_in);
    h.warn = help.find("stop playing like you") != std::string::npos;
    std::vector<std::string> given; { std::string cur; for (char ch : help) { if (ch == '\n') { given.push_back(cur); cur.clear(); } else cur += ch; } given.push_back(cur); }
    auto lay = [&](float sc, int maxl, Ws5cHelp& out) {
        out.sc = sc; out.lines.clear(); out.width.clear();
        const float sp = ws_tw(S, " ", sc);
        for (const std::string& g : given) {
            std::vector<Ws5cUnit> line; float lw = 0;
            for (const Ws5cUnit& u : ws5c_units(g)) {
                const float uw = ws5c_unit_w(S, u, sc), add = line.empty() ? uw : sp + uw;
                if (!line.empty() && lw + add > kWs5cHelpW) { out.lines.push_back(line); out.width.push_back(lw); line.clear(); lw = 0; }
                lw += line.empty() ? uw : sp + uw; line.push_back(u);
            }
            if (!line.empty() || g.empty()) { out.lines.push_back(line); out.width.push_back(lw); }
        }
        if (int(out.lines.size()) > maxl) return false;
        for (float w : out.width) if (w > kWs5cHelpW) return false;
        return true;
    };
    // one line large, else two smaller, else three (the GT1 explainer), else shrink until it fits: never "...", never cut
    if (given.size() == 1 && lay(0.86f, 1, h)) return h;
    if (lay(0.74f, 2, h)) return h;
    if (lay(0.62f, 3, h)) return h;
    for (float sc = 0.58f; sc > 0.3f; sc -= 0.04f) if (lay(sc, 3, h)) return h;
    return h;
}
inline Pic paint_ws_help(const Set& S, const std::string& help)
{
    if (!S.art || !S.art->font.ok()) return Pic();
    const jpart::MenuA* m = S.menu;
    static thread_local std::string bkey; static thread_local Canvas base;   // the bar is kept; only the words change
    const std::string key = (m ? ws5c_fp(m->help_pl) + ws5c_fp(m->gold_line) : std::string("-")) + ws5c_fp(S.art->pl[4]);
    if (key != bkey) {
        base.make(1280, kAHelpH + 16);
        if (m && m->help_pl.ok()) base.image(m->help_pl, 0, 8, 1280, kAHelpH, 0.95f);
        else panel(base, *S.art, 0, 8, 1280, kAHelpH, 24, 1.0f);
        if (m && m->gold_line.ok()) { base.image(m->gold_line, 0, 2, 1280, 10, 0.9f); base.image(m->gold_line, 0, kAHelpH + 4, 1280, 10, 0.9f); }
        bkey = key;
    }
    Canvas c = base;
    const Ws5cHelp h = ws5c_help_layout(S, help);
    const float sc = h.sc, pitch = 34 * sc + 2, sp = ws_tw(S, " ", sc), gh = 30 * sc;
    const int n = int(h.lines.size());
    const float mid = 8 + kAHelpH * 0.5f, base0 = mid + 11 * sc - (n - 1) * pitch * 0.5f;
    // the 60 % floor: the flame of the Main Menu at the bar's left, and the line in amber (also in words: "would stop playing like you")
    if (h.warn && m && m->fire.ok()) c.image(m->fire, 4, mid - 34, 92, 68, 0.9f, jpskin::GLOW);
    for (int k = 0; k < n; k++) {
        float x = kWs5cHelpX; const float b = base0 + k * pitch;
        for (const Ws5cUnit& u : h.lines[size_t(k)]) {
            if (u.glyph >= 0) x = ws5c_glyph_draw(c, S, ws5c_glyph(S, u.glyph), x, b - gh * 0.8f, gh, sc, kWsWhite, 1.0f) + sp;
            else { ws5c_ink(c, S, x, b, u.s, sc, h.warn ? kWs5cAmber : kWs5cWhite); x += ws_tw(S, u.s, sc) + sp; }
        }
    }
    return finish(c, 0, kAHelpY - 8);
}
// ---- the guide strip: the game's strip with every key's glyph and its word (ink, as the game's guide text) -----------------------------
struct Ws5cGuideItem { float x = 0, gw = 0; Ws5cGlyph g; std::string word; };
struct Ws5cGuide { float w = 0, sc = 0.75f, gh = 26; std::vector<Ws5cGuideItem> items; };
inline Ws5cGuide ws5c_guide_layout(const Set& S, const std::vector<WsKey>& keys)
{
    Ws5cGuide L;
    for (float sc = 0.75f, gap = 24; ; sc -= 0.03f, gap = std::max(12.0f, gap - 2)) {   // narrower words and gaps until it fits the screen
        L.sc = sc; L.items.clear();
        float x = 36;
        for (const WsKey& k : keys) {
            Ws5cGuideItem it; it.g = ws5c_glyph(S, k.glyph); it.word = ws5c_no_record(k.word);
            it.x = x; it.gw = ws5c_glyph_w(S, it.g, L.gh, sc);
            x += it.gw + 6 + ws_tw(S, it.word, sc) + gap;
            L.items.push_back(it);
        }
        L.w = x - gap + 36;
        if (L.w <= 1240 || sc < 0.5f) break;
    }
    return L;
}
inline Pic paint_ws_guide(const Set& S, const std::vector<WsKey>& keys)
{
    if (!S.art || !S.art->font.ok() || !S.art->guide_ok() || keys.empty()) return Pic();
    const jpart::Art& a = *S.art;
    const Ws5cGuide L = ws5c_guide_layout(S, keys);
    const float H = 39, w = std::min(1270.0f, L.w);
    Canvas c; c.make(int(std::ceil(w)), int(H));
    c.image(a.guide[0], 0, 0, 32, H, 1.0f); c.image(a.guide[1], 32, 0, w - 64, H, 1.0f); c.image(a.guide[2], w - 32, 0, 32, H, 1.0f);
    for (const Ws5cGuideItem& it : L.items) {
        const float x = ws5c_glyph_draw(c, S, it.g, it.x, (H - L.gh) / 2, L.gh, L.sc, kWsInk, 1.0f);
        ws5c_say(c, S, x + 6, 28, ws_fit(S, it.word, 1240, L.sc), L.sc, kWsInk, 1.0f);
    }
    return finish(c, int(640 - c.w / 2), kAGuideY);
}
// ---- the toast: the game's notice window, its busy icon turned into the Main Menu flame; the name and "Still you" in amber -------------
inline float ws5c_number(Canvas* c, const Set& S, float x, float base, const std::string& s, float h, bool gold);   // below (the digit faces)
inline Pic paint_ws_toast(const Set& S, const std::string& text_in)
{
    if (!S.art || !S.art->font.ok() || text_in.empty()) return Pic();
    const jpart::Art& a = *S.art; const Ws5cArt& w5 = S.extra.w5c;
    const std::string text = ws5c_no_record(text_in);
    WsView q; q.toast = text;
    const WsRect r = ws_geom(S, q).toast;
    // the parts: "<what changed>:" on the online room's dark label bar (amber), the steps (warm white), and a closing "<meter name> NN%"
    // sentence (the model's words, whatever the meter is called: "Original play 86%") in gold with its share in the results' chrome digits
    std::string head, rest = text, still, pct;
    const size_t colon = text.find(": ");
    if (colon != std::string::npos && colon < 32) { head = text.substr(0, colon + 1); rest = text.substr(colon + 1); }
    if (!rest.empty() && rest.back() == '%') {
        size_t d = rest.size() - 1; while (d > 0 && rest[d - 1] >= '0' && rest[d - 1] <= '9') d--;
        const size_t dot = rest.rfind(". ", d);
        const size_t s0 = dot == std::string::npos ? 0 : dot + 2;
        // only a short closing sentence that is words then the share ("Original play 86%"), never a whole line of numbers
        if (d < rest.size() - 1 && d > s0 && d - s0 <= 24 && rest.find_first_of("0123456789", s0) == d) {
            still = rest.substr(s0, d - s0); pct = rest.substr(d); rest = rest.substr(0, s0);
        }
    }
    auto width = [&](float sc) {
        return ws_tw(S, head, sc) + (head.empty() ? 0 : 14) + ws_tw(S, rest, sc) + ws_tw(S, still, sc) + (pct.empty() ? 0.0f : ws5c_number(nullptr, S, 0, 0, pct, 34 * sc / 0.8f, false));
    };
    float sc = 0.8f;
    while (width(sc) > r.w - 56 && sc > 0.4f) sc -= 0.02f;   // the geometry is sized for 0.8; never cut a longer one
    Canvas c; c.make(r.w, r.h);
    if (a.note[0].ok() && a.note[1].ok() && a.note[2].ok()) {
        const float k = r.h / 228.0f, cw = 64 * k;
        c.image(a.note[0], 0, 0, cw, float(r.h), 1.0f); c.image(a.note[1], cw, 0, r.w - 2 * cw, float(r.h), 1.0f); c.image(a.note[2], r.w - cw, 0, cw, float(r.h), 1.0f);
    } else panel(c, a, 0, 0, float(r.w), float(r.h), 24, 1.0f);
    if (w5.line.ok()) c.image(w5.line, 24, r.h - 11.0f, r.w - 48.0f, 5, 0.6f);
    else if (S.menu && S.menu->gold_line.ok()) c.image(S.menu->gold_line, 24, r.h - 12.0f, r.w - 48.0f, 6, 0.7f);
    float x = (r.w - width(sc)) / 2; const float b = r.h / 2.0f + 10;
    if (!head.empty()) {
        if (w5.bar_long.ok()) c.image(w5.bar_long, x - 12, b - 27, ws_tw(S, head, sc) + 60, 36, 0.95f);
        x += ws5c_ink(c, S, x, b, head, sc, kWs5cAmber) + 14;
    }
    if (!rest.empty()) x += ws5c_ink(c, S, x, b, rest, sc, kWs5cBody);
    if (!still.empty()) x += ws5c_ink(c, S, x, b, still, sc, kWs5cGold);
    if (!pct.empty()) ws5c_number(&c, S, x, b + 2, pct, 34 * sc / 0.8f, false);
    return finish(c, r.x, r.y);
}
// ---- the dialog ---------------------------------------------------------------------------------------------------------------------------
// the general dialog window (hanyou_window: left, middle, right; its halftone and swirl), kept per size; the pause panel when it is missing
inline const Canvas& ws5c_window(const Set& S, int W, int H)
{
    static thread_local std::string bkey; static thread_local Canvas base;
    const jpart::Art& a = *S.art;
    const std::string key = ws5c_fp(a.win[0]) + ws5c_fp(a.win[1]) + ws5c_fp(a.win[2]) + ws5c_fp(a.halftone) + ws5c_fp(a.swirl) + ws5c_fp(a.pl[4]) +
                            (S.menu ? ws5c_fp(S.menu->deco) : std::string("-")) + std::to_string(W) + "x" + std::to_string(H);
    if (key == bkey) return base;
    base.make(W, H);
    if (a.dialog_ok()) {
        const float s = H / 320.0f, cw = 32 * s;
        base.image(a.win[0], 0, 0, cw, float(H), 1.0f); base.image(a.win[2], cw, 0, W - 2 * cw, float(H), 1.0f); base.image(a.win[1], W - cw, 0, cw, float(H), 1.0f);
        if (a.halftone.ok()) base.image(a.halftone, cw, 10, 260, 200, 0.5f, jpskin::GLOW);
        if (a.swirl.ok()) base.image(a.swirl, W - cw - 280, 30, 270, 160, 0.7f);
    } else panel(base, a, 0, 0, float(W), float(H), 48, 1.0f);
    if (S.menu && S.menu->deco.ok()) base.image(S.menu->deco, W - 78.0f, 8, 64, 64, 0.8f);
    bkey = key;
    return base;
}
// ---- buttons: Customize's "Set" hex plate (set_pl_000 / 002 / 001: a bronze fill in a gold rim), the selected one ringed by its neon rim
// glow (set_pl_ef_000 / 001, additive: only the ring shows). Glyph + words lettered white on the plate; no glow behind the words (owner).
// kind 0 = the selected / primary action, 1 = another action, 2 = back (the plate dimmed). Returns its width (measure only when c is null).
constexpr float kWs5cBtnH = 46;
inline float ws5c_capsule(Canvas* c, const Set& S, float x, float y, int glyph, const std::string& word, int kind, float sc = 0.72f)
{
    const Ws5cArt& w5 = S.extra.w5c;
    const float H = kWs5cBtnH, gh = 26, k = H / 67.0f, cap = 32 * k;
    const Ws5cGlyph g = ws5c_glyph(S, glyph);
    const std::string w = ws_fit(S, word, 300, sc);
    const float bw = cap + 6 + ws5c_glyph_w(S, g, gh, sc) + 8 + ws_tw(S, w, sc) + cap + 4;
    if (!c) return bw;
    const jpart::Art& a = *S.art;
    const float t = kind == 2 ? 0.62f : 1.0f;
    if (w5.buttons_ok()) {
        c->image(w5.set_pl[0], 0, 0, float(w5.set_pl[0].w), float(w5.set_pl[0].h), x, y, cap, H, 1.0f, jpskin::OVER, t, t, t);
        c->image(w5.set_pl[2], 0, 0, float(w5.set_pl[2].w), float(w5.set_pl[2].h), x + cap, y, bw - 2 * cap, H, 1.0f, jpskin::OVER, t, t, t);
        c->image(w5.set_pl[1], 0, 0, float(w5.set_pl[1].w), float(w5.set_pl[1].h), x + bw - cap, y, cap, H, 1.0f, jpskin::OVER, t, t, t);
        if (kind == 0 && w5.rim_ok()) {   // the ring: 90 px art around the 67 px plate, so it reaches ~11.5 art px past every edge
            static thread_local std::string mk; static thread_local Image mir;
            const std::string key = ws5c_fp(w5.set_ef[0]); if (key != mk) { mir = mirror_x(w5.set_ef[0]); mk = key; }
            const float o = 11.5f * k, eh = 90 * k, ew = 64 * k, ex = x - o, ey = y - o, ewid = bw + 2 * o;
            c->image(w5.set_ef[0], ex, ey, ew, eh, 1.0f, jpskin::GLOW);
            c->image(w5.set_ef[1], ex + ew, ey, std::max(0.0f, ewid - 2 * ew), eh, 1.0f, jpskin::GLOW);
            c->image(mir, ex + ewid - ew, ey, ew, eh, 1.0f, jpskin::GLOW);
        }
    } else if (a.guide_ok()) {   // without the Customize set: the guide-strip plate (dark words), the primary with the cursor line
        c->image(a.guide[0], x, y + 3, 32, H - 6, t); c->image(a.guide[1], x + 32, y + 3, bw - 64, H - 6, t); c->image(a.guide[2], x + bw - 32, y + 3, 32, H - 6, t);
        if (kind == 0 && a.cursorline.ok()) c->image(a.cursorline, 0, 0, float(a.cursorline.w), 26, x + 14, y + H - 12, bw - 28, 20, 0.9f, jpskin::GLOW);
        const float gx = ws5c_glyph_draw(*c, S, g, x + cap + 6, y + (H - gh) / 2, gh, sc, kWsInk, 1.0f);
        ws5c_say(*c, S, gx + 8, y + H / 2 + 10, w, sc, kWsInk, 1.0f, false);
        return bw;
    }
    const float gx = ws5c_glyph_draw(*c, S, g, x + cap + 6, y + (H - gh) / 2, gh, sc, kWsWhite, t);
    ws5c_ink(*c, S, gx + 8, y + H / 2 + 10, w, sc, kind == 2 ? kWs5cGrey : kWs5cWhite);
    return bw;
}
struct Ws5cCap { int glyph; std::string word; int kind; };
inline void ws5c_capsules(Canvas& c, const Set& S, float W, float y, const std::vector<Ws5cCap>& caps)
{
    std::vector<Ws5cCap> v; for (const Ws5cCap& k : caps) if (!k.word.empty()) v.push_back(k);
    // the largest size at which the row fits inside the window's frame (never past its edges)
    float sc = 0.72f, tot = 0;
    for (;; sc -= 0.04f) { tot = 0; for (const Ws5cCap& k : v) tot += ws5c_capsule(nullptr, S, 0, 0, k.glyph, k.word, k.kind, sc) + 22; if (tot - 22 <= W - 100 || sc < 0.5f) break; }
    float x = (W - (tot - 22)) / 2;
    for (const Ws5cCap& k : v) x += ws5c_capsule(&c, S, x, y, k.glyph, k.word, k.kind, sc) + 22;
}
// ---- numbers in the game's own digit faces: the fight timer's gold italics (time_00N) or the results' chrome italics; '%' and other
// letters lettered in SpFt to match. Each digit advances by its measured ink width (the faces are drawn in square cells).
struct Ws5cInkBox { int l = 0, r = 0, t = 0, b = 0; };
inline Ws5cInkBox ws5c_ink_box(const Image& im)
{
    Ws5cInkBox b{ im.w, -1, im.h, -1 };
    for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++)
        if (im.px[(size_t(y) * im.w + x) * 4 + 3] > 40) { b.l = std::min(b.l, x); b.r = std::max(b.r, x); b.t = std::min(b.t, y); b.b = std::max(b.b, y); }
    if (b.r < b.l) b = { 0, im.w - 1, 0, im.h - 1 };
    return b;
}
// returns its width; measure only when c is null. h = the digit cell's height on screen.
inline float ws5c_number(Canvas* c, const Set& S, float x, float base, const std::string& s, float h, bool gold)
{
    const Ws5cArt& w5 = S.extra.w5c;
    const bool ok = gold ? w5.digits_gold_ok() : w5.digits_chrome_ok();
    const float sc = h / 46.0f;   // the SpFt size that matches the digits' cap
    if (!ok) {   // no digit face: lettered SpFt
        if (c) ws5c_ink(*c, S, x, base, s, sc, gold ? kWs5cGold : kWs5cWhite);
        return ws_tw(S, s, sc);
    }
    if (c && ws5c_sink()) ws5c_sink()->push_back(s);
    float px = x;
    for (char ch : s) {
        const Image* im = nullptr;
        if (ch >= '0' && ch <= '9') im = gold ? &w5.digit_gold[ch - '0'] : &w5.digit_chrome[ch - '0'];
        else if (ch == '.' && gold && w5.digit_gold[10].ok()) im = &w5.digit_gold[10];
        if (im && im->ok()) {
            const Ws5cInkBox b = ws5c_ink_box(*im);
            const float k = h * 0.8f / float(std::max(1, b.b - b.t + 1));   // the ink, not the cell, is h * 0.8 tall (the two faces fill their cells differently)
            // the digit's ink bottom sits on the base line; the next one tucks in under its lean (the faces are italic)
            const float top = base - (b.b + 1) * k;
            if (c) {
                c->image(*im, 0, 0, float(im->w), float(im->h), px - b.l * k + 2, top + 3, im->w * k, im->h * k, 0.5f, jpskin::OVER, 0, 0, 0);   // the drop
                c->image(*im, px - b.l * k, top, im->w * k, im->h * k, 1.0f);
            }
            px += (b.r - b.l + 1) * k * 0.86f;
        } else {
            const std::string one(1, ch);
            const float tsc = sc * (ch == '%' ? 0.62f : 0.8f);
            if (c) { std::vector<std::string>* keep = ws5c_sink(); ws5c_sink() = nullptr; ws5c_ink(*c, S, px + 3, base, one, tsc, gold ? kWs5cGold : kWs5cWhite); ws5c_sink() = keep; }
            px += ws_tw(S, one, tsc) + 6;
        }
    }
    return px - x;
}
// ---- the gauge: the results' slim slanted gauge (battle_result_gauge_s: track, cyan / yellow fill) at its own 16 px height, with the glow
// at its head while it fills; the Options volume bar when the results set is missing
inline void ws5c_bar(Canvas& c, const Set& S, float x, float y, float w, double p, bool gold, float count)
{
    const Ws5cArt& w5 = S.extra.w5c; const jpart::MenuA* m = S.menu; const WsArt& A = S.extra.ws;
    const float f = std::clamp(float(p), 0.0f, 1.0f);
    if (A.gauge_ok()) {
        // the fight HUD's stamina gauge, as the ghost card's meter (lane 5b): base, the orange fill cut to the share (the recent column's a
        // little darker), the frame over both; the results' head glow rides the fill while it counts
        const float H = 30;
        c.image(A.st_base, x, y, w, H, 1.0f);
        if (f > 0) c.image(A.st_fill, 0, 0, A.st_fill.w * f, float(A.st_fill.h), x, y, w * f, H, 1.0f, jpskin::OVER, gold ? 1.0f : 0.72f, gold ? 1.0f : 0.72f, gold ? 1.0f : 0.78f);
        c.image(A.st_frame, x, y, w, H, 1.0f);
        if (f > 0 && w5.gauge_ef.ok() && count < 1.0f) {
            const float gw = 52; const Image& e = w5.gauge_ef;
            c.image(e, e.w - 24.0f, 0, 24, float(e.h), x + w * f - gw * 0.6f, y - 10, gw, H + 20, 0.9f * (1 - count), jpskin::GLOW);
        }
        return;
    }
    if (w5.gauge_ok()) {
        // readable: 24 px (the art's 16 scaled 1.5), seated in the pause row band so the dark track shows against the panel; the track
        // drawn twice (its own art is faint at the panel's dark); the fill cut to the share
        const float H = 24; const Image& tr = w5.gauge[0]; const Image& fl = w5.gauge[gold ? 2 : 1];
        if (S.art->band.ok()) c.image(S.art->band, 0, 0, float(S.art->band.w), 50, x - 8, y - 7, w + 16, H + 14, 1.0f);
        c.image(tr, x, y, w, H, 1.0f); c.image(tr, x, y, w, H, 0.8f);
        if (f > 0) c.image(fl, 0, 0, fl.w * f, float(fl.h), x, y, w * f, H, 1.0f);
        if (f > 0 && w5.gauge_ef.ok() && count < 1.0f) {   // the glow riding the head as it fills, gone when it settles
            const float gw = 48; const Image& e = w5.gauge_ef;
            c.image(e, e.w - 24.0f, 0, 24, float(e.h), x + w * f - gw * 0.6f, y - 12, gw, 48, 0.9f * (1 - count), jpskin::GLOW);
        }
        return;
    }
    if (!m || !m->grade0.ok() || !m->grade1.ok()) return;
    c.image(m->grade0, x, y, w, 16, 1.0f);
    if (f > 0) c.image(m->grade1, 0, 0, m->grade1.w * f, float(m->grade1.h), x, y, w * f, 16, 1.0f);
}
// ---- the heading: the in-game menu bar's title plate (mm_menu_title_pl_000, its flame emblem at the left) with the words lettered gold
// and leaning, the same for every card (the cut gold face lacks letters for some headings: one look for all, owner 2026-11-30)
inline void ws5c_heading(Canvas& c, const Set& S, const std::string& s, float maxw, float slide)
{
    const Ws5cArt& w5 = S.extra.w5c; const jpart::MenuA* m = S.menu;
    const float e = ws_ease_out(slide), dx = -70.0f * (1.0f - e), al = ws_lerp(0.35f, 1.0f, e);
    float tx = 52;
    if (w5.title_pl.ok()) { c.image(w5.title_pl, 14 + dx, 22, 620, 77, al); tx = 96; }
    else if (m && m->title_bar.ok()) c.image(m->title_bar, 22 + dx, 20, 600, 74, al);
    float sc = 1.0f; while (ws_tw(S, s, sc) > maxw - (tx - 52) && sc > 0.5f) sc -= 0.04f;
    ws5c_ink(c, S, tx + dx, 74, ws_fit(S, s, maxw - (tx - 52), sc), sc, kWs5cTitle, al);
}
// a divider: the results' soft rule (battle_result_line_000), else the pause header rule
inline void ws5c_rule(Canvas& c, const Set& S, float x, float y, float w)
{
    if (S.extra.w5c.line.ok()) c.image(S.extra.w5c.line, x, y, w, 6, 0.85f);
    else c.image(S.art->rule, x, y, w, 8, 1.0f);
}
// an inner panel: the online search result's info panel (a notch header, stripe rows), stretched to the box; the pause panel 9-slice when
// it is missing. Its flat gold bands are toned down to a dark bronze edge (QA round 2: they shouted over the words), once per picture, for
// every card that uses it (the Why? card, the Rebuild cards, the setup body); muted: the whole panel a step darker still (Rebuild).
inline const Image& ws5c_info_toned(const Image& ip)
{
    static thread_local std::string key; static thread_local Image toned;
    const std::string k = ws5c_fp(ip);
    if (k == key) return toned;
    toned = ip;
    for (size_t i = 0; i + 3 < toned.px.size(); i += 4) {
        uint8_t* q = &toned.px[i];
        const int r = q[0], g = q[1], b = q[2];
        if (r > 90 && g > 70 && b < g * 0.7f && r > b + 50) {   // the gold: warm, bright, little blue
            const float l = (r * 0.3f + g * 0.59f + b * 0.11f) / 255.0f;
            q[0] = uint8_t(std::min(255.0f, 92 * l + 18)); q[1] = uint8_t(std::min(255.0f, 70 * l + 12)); q[2] = uint8_t(std::min(255.0f, 40 * l + 6));
        }
    }
    key = k;
    return toned;
}
inline void ws5c_frame(Canvas& c, const Set& S, float x, float y, float w, float h, bool muted = false)
{
    const Image& raw = S.extra.w5c.info_pl;
    const float k = muted ? 0.8f : 1.0f;
    if (raw.ok()) { const Image& ip = ws5c_info_toned(raw); c.image(ip, 0, 0, float(ip.w), float(ip.h), x, y, w, h, 0.96f, jpskin::OVER, k, k, k); }
    else panel(c, *S.art, x, y, w, h, 22, 0.92f);
}
// a sample size ("41 of 340"): its numbers in the results' chrome digits, the words lettered grey; right-aligned at rx. Returns its width.
inline float ws5c_count(Canvas* c, const Set& S, float rx, float base, const std::string& s, float h)
{
    std::vector<std::string> tok; std::string cur;
    for (char ch : s) { if (ch == ' ') { tok.push_back(cur); cur.clear(); } else cur += ch; }
    tok.push_back(cur);
    const float sc = h / 40.0f, sp = ws_tw(S, " ", sc);
    auto num = [](const std::string& q) { return !q.empty() && q.find_first_not_of("0123456789%") == std::string::npos; };
    float w = 0;
    for (size_t i = 0; i < tok.size(); i++) w += (i ? sp : 0) + (num(tok[i]) ? ws5c_number(nullptr, S, 0, 0, tok[i], h, false) : ws_tw(S, tok[i], sc));
    if (!c) return w;
    if (ws5c_sink()) ws5c_sink()->push_back(s);
    std::vector<std::string>* keep = ws5c_sink(); ws5c_sink() = nullptr;
    float x = rx - w;
    for (size_t i = 0; i < tok.size(); i++) {
        if (i) x += sp;
        if (num(tok[i])) x += ws5c_number(c, S, x, base, tok[i], h, false);
        else x += ws5c_ink(*c, S, x, base, tok[i], sc, kWs5cGrey);
    }
    ws5c_sink() = keep;
    return w;
}
// a label on the dark slanted bar of the online room (pl_ar_long_000)
inline void ws5c_label(Canvas& c, const Set& S, float x, float base, const std::string& s, float w)
{
    const Image& b = S.extra.w5c.bar_long;
    const std::string t = ws_fit(S, s, w - 16, 0.6f);
    if (b.ok()) c.image(b, x - 10, base - 22, std::min(w + 20, ws_tw(S, t, 0.6f) + 90), 30, 0.95f);
    ws5c_ink(c, S, x, base, t, 0.6f, kWs5cGrey);
}
// a body line in the game's menu body look (warm white, a soft rim and drop); the words carrying a number, and the given key words, in
// the game's gold (an accent on the word, never a fill behind it)
inline void ws5c_rich(Canvas& c, const Set& S, float x, float base, const std::string& line, float sc, const std::vector<std::string>& keys, bool grey = false)
{
    const std::string l = ws5c_no_record(line);
    if (ws5c_sink()) ws5c_sink()->push_back(l);
    std::vector<std::string>* keep = ws5c_sink(); ws5c_sink() = nullptr;
    std::vector<bool> hot; std::vector<std::string> w; std::string cur;
    for (char ch : l) { if (ch == ' ') { w.push_back(cur); cur.clear(); } else cur += ch; }
    w.push_back(cur);
    hot.assign(w.size(), false);
    for (size_t i = 0; i < w.size(); i++) for (char ch : w[i]) if (ch >= '0' && ch <= '9') hot[i] = true;
    for (const std::string& k : keys) {   // a key phrase (one or more words) wherever it appears
        if (k.empty()) continue;
        std::vector<std::string> kw; std::string q; for (char ch : k) { if (ch == ' ') { kw.push_back(q); q.clear(); } else q += ch; } kw.push_back(q);
        for (size_t i = 0; i + kw.size() <= w.size(); i++) {
            bool m = true;
            for (size_t j = 0; j < kw.size() && m; j++) { std::string a = w[i + j]; while (!a.empty() && std::string(".,:;!?'s").find(a.back()) != std::string::npos && a.size() > kw[j].size()) a.pop_back(); m = a == kw[j]; }
            if (m) for (size_t j = 0; j < kw.size(); j++) hot[i + j] = true;
        }
    }
    const float sp = ws_tw(S, " ", sc);
    for (size_t i = 0; i < w.size(); i++) {
        if (!w[i].empty()) x += ws5c_ink(c, S, x, base, w[i], sc, hot[i] ? kWs5cAccent : grey ? kWs5cGrey : kWs5cBody);
        x += sp;
    }
    ws5c_sink() = keep;
}
inline void ws5c_paint_card(Canvas& c, const Set& S, const WsCard& k, float count)
{
    const Extra& e5 = S.extra;
    const float W = float(c.w), L = 56, R = W - 56;
    const float e = ws_ease_out(count);
    const float fw = k.from.empty() ? 0.0f : std::min(250.0f, ws_tw(S, k.from, 0.56f));
    ws5c_heading(c, S, k.title, std::min(540.0f, R - L - (fw > 0 ? fw + 40 : 0)), 1.0f);
    if (fw > 0) ws5c_ink(c, S, R - fw, 62, ws_fit(S, k.from, 250, 0.56f), 0.56f, kWs5cGrey);
    ws5c_rule(c, S, 30, 104, W - 60);
    if (k.kind == 0 && k.bars) {
        // one info panel, two columns: recent (chrome digits, cyan gauge) and the comparison (gold digits, yellow gauge), counting up
        const float cw = (R - L - 70) / 2, xa = L, xb = L + cw + 70;
        ws5c_frame(c, S, L - 22, 114, R - L + 44, 170);
        const std::string big[2] = { ws_count_word(k.big_a, count), ws_count_word(k.big_b, count) };
        const std::string lab[2] = { k.label_a, k.label_b }, sz[2] = { k.size_a, k.size_b };
        const double p[2] = { k.pa * e, k.pb * e };
        for (int i = 0; i < 2; i++) {
            const float x = i ? xb : xa;
            ws5c_label(c, S, x, 152, lab[i], cw);
            ws5c_number(&c, S, x, 214, big[i], 54, i == 1);
            ws5c_count(&c, S, x + cw, 210, ws_count_word(sz[i], count), 24);   // the sample counts up in step with the share
            ws5c_bar(c, S, x, 236, cw, p[i], i == 1, count);
        }
        if (e5.arrows_ok()) {   // Character Select's window arrow between them: "compared with"
            const float ah = 30, aw = e5.arrow_r.w * (ah / e5.arrow_r.h);
            c.image(e5.arrow_r, (xa + cw + xb) / 2 - aw / 2, 190, aw, ah, 1.0f);
        }
        int n = 0;
        for (const std::string& l : k.lines)
            for (const std::string& w : ws_wrap(S, ws5c_no_record(l), R - L, 0.62f, 2)) if (n < 2) ws5c_rich(c, S, L, 308 + 24.0f * n++, w, 0.62f, {});
    } else if (k.kind == 3) {
        // a progress card ("Rebuild my ghost"): the share done in the timer's gold digits, one wide results gauge filling, the step words
        ws5c_frame(c, S, L - 22, 114, R - L + 44, 222, true);
        const double p = std::clamp(k.pa, 0.0, 1.0);
        const std::string pc = std::to_string(int(std::lround(p * 100))) + "%";
        ws5c_label(c, S, L, 152, k.lines.empty() ? std::string("Working") : k.lines[0], R - L - 180);
        ws5c_number(&c, S, R - ws5c_number(nullptr, S, 0, 0, pc, 50, true), 206, pc, 50, true);
        ws5c_bar(c, S, L, 222, R - L, p, true, p < 1 ? 0.4f : 1.0f);   // the head glow while it runs
        int n = 0;
        for (size_t i = 1; i < k.lines.size(); i++) {
            // "Circle: cancel." is said once, by the Cancel button and the guide strip: not again in the card's words
            std::string l = ws5c_no_record(k.lines[i]);
            for (const char* cc : { " Circle: cancel.", "Circle: cancel.", " Circle: cancel", "Circle: cancel" })
                for (size_t at; (at = l.find(cc)) != std::string::npos;) l.erase(at, std::strlen(cc));
            while (!l.empty() && l.back() == ' ') l.pop_back();
            if (l.empty()) continue;
            for (const std::string& w : ws_wrap(S, l, R - L, 0.64f, 2)) if (n < 3) { ws5c_rich(c, S, L, 276 + 26.0f * n, w, 0.64f, {}, i > 1); n++; }
        }
    } else {
        // lines only (confirm, result, a card without numbers): the panel sized to its lines, centred in the body's room
        std::vector<std::string> ls;
        for (const std::string& l : k.lines) for (const std::string& w : ws_wrap(S, ws5c_no_record(l), R - L, 0.72f, 3)) if (ls.size() < 6) ls.push_back(w);
        const float bh = std::max(110.0f, ls.size() * 32.0f + 52), by = 114 + std::max(0.0f, (222 - bh) / 2);
        ws5c_frame(c, S, L - 22, by, R - L + 44, bh, k.kind == 2 || k.kind == 4);
        const float y0 = by + (bh - ls.size() * 32.0f) / 2 + 23;
        for (size_t i = 0; i < ls.size(); i++) ws5c_rich(c, S, L, y0 + 32.0f * i, ls[i], 0.72f, {});
    }
    ws5c_capsules(c, S, W, 352, { { 0, k.act1, 0 }, { 4, k.act2, 1 }, { 1, k.kind == 3 ? "Cancel" : "Close", 2 } });
}
// ---- lane 5e: the guided setup's cards and the Coming next card ------------------------------------------------------------------------
// Native pieces (Ws5eArt, the 5e loads; Ws5cArt for the digits, the row bar, the panel, the heading): Victory Road's step chips
// (vr_challenge_pl_*), its red check in its hexagon (vr_rule_base + vr_rule_check) on a done step and its red-gold cleared rule as the
// setup's progress track, the step numbers in the game's digit faces (this step gold, lit as a selected row: a dark plate in a gold rim with
// the cursor line glowing at its foot, never a gold fill); step 1 shows whose ghost it is (the Character Select icon clipped in the online
// room's gold slanted frame pl_chara_l_000 / its mask, else the name's initials lettered gold in it) with the name on Character Select's
// name plate waku_name_000; the body in the info panel sized to its words. Coming next: every item on the online room's dark slanted bar
// led by Character Select's yellow arrow, the item's name in the game's gold. Words are never cut: a long line steps its size down, then
// wraps. Motion by count only (deterministic): this step's chip lights and the cleared rule runs to it; the Coming next rows slide in one
// after another. Every piece is optional: a missing one keeps a plainer look.
// premultiplied src onto dst at (ox, oy) with alpha al
inline void ws5e_blit(Canvas& d, const Canvas& s, int ox, int oy, float al)
{
    if (al <= 0) return;
    for (int y = 0; y < s.h; y++) for (int x = 0; x < s.w; x++) {
        const float* p = &s.c[(size_t(y) * s.w + x) * 4];
        if (p[3] > 0) d.over(ox + x, oy + y, p[0] * al, p[1] * al, p[2] * al, p[3] * al);
    }
}
// words fitted without cutting: the largest size from sc down to lo at which they wrap into maxl lines (else lo, as many lines as it takes);
// a last line of one short word (an orphan) takes a size a little smaller that pulls it up, when there is one within 12 %
struct Ws5eLines { std::vector<std::string> l; float sc = 0; };
inline Ws5eLines ws5e_fit_lines(const Set& S, const std::string& s, float w, float sc, float lo, int maxl)
{
    Ws5eLines o;
    if (s.empty()) return o;
    for (float k = sc;; k -= 0.02f) {
        const float kk = std::max(k, lo);
        o.l = ws_wrap(S, s, w, kk, 99); o.sc = kk;
        if (int(o.l.size()) <= maxl || kk <= lo) break;
    }
    if (o.l.size() > 1 && o.l.back().find(' ') == std::string::npos && ws_tw(S, o.l.back(), o.sc) < w * 0.25f)
        for (float kk = o.sc - 0.02f; kk >= std::max(lo, o.sc * 0.88f); kk -= 0.02f) {
            std::vector<std::string> t = ws_wrap(S, s, w, kk, 99);
            if (t.size() < o.l.size()) { o.l = t; o.sc = kk; break; }
        }
    return o;
}
// Victory Road's chip (arrow-in cap, middle, arrow-out cap) at height h; tint t (1 = as painted; tg / tb: a coloured tint)
inline void ws5e_chip(Canvas& c, const Ws5eArt& w, float x, float y, float cw, float h, float al, float t, float tg = -1, float tb = -1)
{
    const float k = h / float(std::max(1, w.chip[0].h)), lw = w.chip[0].w * k, rw = w.chip[2].w * k;
    const float g = tg < 0 ? t : tg, b = tb < 0 ? t : tb;
    auto one = [&](const Image& im, float dx, float dw) { c.image(im, 0, 0, float(im.w), float(im.h), dx, y, dw, h, al, jpskin::OVER, t, g, b); };
    one(w.chip[0], x, lw); one(w.chip[1], x + lw - 1, std::max(0.0f, cw - lw - rw) + 2); one(w.chip[2], x + cw - rw, rw);
}
// A chip lit as the menu lights a selected row: the chip's shape (its coverage, made solid) as a dark plate inside a 2 px gold rim, the
// plate a little warmer toward its foot; rim strength g (0..1)
inline void ws5e_lit_chip(Canvas& c, const Ws5eArt& w, float x, float y, float cw, float h, float g)
{
    const int P = 4, W = int(std::ceil(cw)) + 2 * P, H = int(std::ceil(h)) + 2 * P;
    Canvas t; t.make(W, H);
    ws5e_chip(t, w, float(P), float(P), cw, h, 1.0f, 1.0f);
    std::vector<float> cov(size_t(W) * H);
    for (size_t i = 0; i < cov.size(); i++) cov[i] = std::min(1.0f, t.c[i * 4 + 3] * 3.0f);   // the pale chip's shape, solid
    Canvas o; o.make(W, H);
    for (int yy = 0; yy < H; yy++) for (int xx = 0; xx < W; xx++) {
        float rim = 0;
        for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) {
            const int X = xx + dx, Y = yy + dy; if (X < 0 || Y < 0 || X >= W || Y >= H || dx * dx + dy * dy > 5) continue;
            rim = std::max(rim, cov[size_t(Y) * W + X]);
        }
        const float k = cov[size_t(yy) * W + xx], f = ws_clamp01((yy - P) / std::max(1.0f, h));
        if (rim > 0) o.over(xx, yy, 1.0f * rim * g, 0.80f * rim * g, 0.26f * rim * g, rim * g);
        if (k > 0) { const float r = ws_lerp(0.07f, 0.17f, f), gg = ws_lerp(0.06f, 0.12f, f), b = ws_lerp(0.06f, 0.07f, f); o.over(xx, yy, r * k, gg * k, b * k, k); }
    }
    ws5e_blit(c, o, int(std::lround(x)) - P, int(std::lround(y)) - P, 1.0f);
}
// The setup's progress: one chip per step across the window under the heading rule, each with its brushed numeral; a done step carries
// the red check in its hexagon, this step's chip lights up with the count (a cursor-line flash under it), the steps to come stay faint;
// the cleared rule runs under the chips from the first to this one. Returns false when the chips are not there (the caller marks the
// steps its plainer way).
inline bool ws5e_track(Canvas& c, const Set& S, float x0, float x1, float y, int steps, int at, float count)
{
    const Ws5eArt& w = S.extra.w5e; const jpart::Art& a = *S.art;
    if (!w.chips_ok() || steps < 1 || steps > 8) return false;
    const float e = ws_ease_out(count), h = 28, ov = 16;
    const float cw = (x1 - x0 + ov * (steps - 1)) / steps;
    auto cx = [&](int i) { return x0 + i * (cw - ov) + cw * 0.5f; };
    if (w.cleared.ok() && at > 1) {   // the cleared rule up to this step's chip, running on with the count
        const float from = cx(0) - cw * 0.5f, to = ws_lerp(cx(at - 2), cx(at - 1), e);
        c.image(w.cleared, 0, 0, float(w.cleared.w), float(w.cleared.h), from, y + h + 2, std::max(1.0f, to - from), 7, 0.95f);
    }
    for (int i = 0; i < steps; i++) {
        const float x = x0 + i * (cw - ov);
        const bool done = i + 1 < at, now = i + 1 == at;
        if (now) {   // this step, lit as the menu lights a selected row: a dark plate inside a gold rim, the cursor line glowing along its foot
            const float g = ws_lerp(0.35f, 1.0f, e);
            ws5e_lit_chip(c, w, x, y, cw, h, g);
            if (a.cursorline.ok()) c.image(a.cursorline, 0, 0, float(a.cursorline.w), 26, x + 22, y + h - 13, cw - 44, 22, ws_lerp(1.0f, 0.7f, e), jpskin::GLOW);
        } else ws5e_chip(c, w, x, y, cw, h, done ? 0.8f : 0.3f, done ? 0.9f : 0.5f);
        const float mx = x + cw - 30 - 22;   // done: the red check in its hexagon near the chip's arrow end
        if (done && w.mark.ok()) c.image(w.mark, mx, y + 3, 24, 22, 1.0f);
        if (done && w.check.ok()) c.image(w.check, mx + 1, y + 1, 24, 22, 1.0f);
        // the step number in the game's digit faces: gold (the timer's) for this step, chrome (the results') for the others
        const std::string d = (i + 1 < 10 ? "0" : "") + std::to_string(i + 1);
        Canvas t; t.make(int(cw), int(h + 20));
        std::vector<std::string>* keep = ws5c_sink(); ws5c_sink() = nullptr;
        ws5c_number(&t, S, 6, h * 0.5f + 10 + 11, d, now ? 30 : 26, now);
        ws5c_sink() = keep;
        ws5e_blit(c, t, int(std::lround(x + 30)), int(std::lround(y - 10)), done ? 0.85f : now ? ws_lerp(0.5f, 1.0f, e) : 0.45f);
    }
    return true;
}
// whose ghost it is: the Character Select icon clipped by the gold frame's mask (else the name's initials lettered gold on the title
// plate's red-brown), the frame over it. Returns the block's width (0: nothing drawn).
inline float ws5e_face(Canvas& c, const Set& S, const WsView& v, float x, float y, float h)
{
    const Ws5eArt& w = S.extra.w5e; const Extra& e = S.extra;
    const auto pit = e.portrait.find(v.portrait);
    const Image* pic = v.portrait >= 0 && pit != e.portrait.end() && pit->second.ok() ? &pit->second : nullptr;
    if (!w.frame_ok()) {   // no gold frame: the portrait in the chip frame (lane 5b's look) or nothing
        if (!pic) return 0;
        const float s = h - 12;
        c.image(*pic, x + 6, y + 6, s, s, 1.0f);
        if (e.chip_frame.ok()) c.image(e.chip_frame, x, y, h, h, 1.0f);
        return h;
    }
    const float k = h / float(w.frame.h), fw = w.frame.w * k;
    const float mw = w.frame_mask.w * k, mh = w.frame_mask.h * k, mx = x + (fw - mw) * 0.5f, my = y + (h - mh) * 0.5f;
    Canvas in; in.make(int(std::ceil(mw)), int(std::ceil(mh)));
    if (pic) {   // cover-fit, the face kept (the icon's top half)
        const float s = std::max(in.w / float(pic->w), in.h / float(pic->h));
        in.image(*pic, (in.w - pic->w * s) * 0.5f, std::min(0.0f, (in.h - pic->h * s) * 0.3f), pic->w * s, pic->h * s, 1.0f);
    } else {
        for (int yy = 0; yy < in.h; yy++) { const float t = yy / float(std::max(1, in.h - 1)); in.fill(0, float(yy), float(in.w), 1, uint8_t(ws_lerp(92, 38, t)), uint8_t(ws_lerp(30, 10, t)), uint8_t(ws_lerp(18, 6, t)), 1.0f); }
        if (S.art->halftone.ok()) in.image(S.art->halftone, 0, 0, float(in.w), float(in.h), 0.35f, jpskin::GLOW);
        const std::string ini = ws_initials(v.name);
        std::vector<std::string>* keep = ws5c_sink(); ws5c_sink() = nullptr;
        float sc = 1.5f; while (ws_tw(S, ini, sc) > in.w - 24 && sc > 0.6f) sc -= 0.05f;
        ws5c_ink(in, S, (in.w - ws_tw(S, ini, sc)) * 0.5f, in.h * 0.5f + 16 * sc * 0.62f, ini, sc, kWs5cTitle);
        ws5c_sink() = keep;
    }
    const Image& mk = w.frame_mask;   // clip by the mask's coverage
    for (int yy = 0; yy < in.h; yy++) for (int xx = 0; xx < in.w; xx++) {
        const int sx = std::clamp(int((xx + 0.5f) / in.w * mk.w), 0, mk.w - 1), sy = std::clamp(int((yy + 0.5f) / in.h * mk.h), 0, mk.h - 1);
        const float m = mk.px[(size_t(sy) * mk.w + sx) * 4 + 3] / 255.0f;
        float* p = &in.c[(size_t(yy) * in.w + xx) * 4]; for (int q = 0; q < 4; q++) p[q] *= m;
    }
    ws5e_blit(c, in, int(std::lround(mx)), int(std::lround(my)), 1.0f);
    c.image(w.frame, x, y, fw, h, 1.0f);
    return fw;
}
// the name on Character Select's name plate (its flame at the left end), lettered gold; returns the plate's height
inline float ws5e_name(Canvas& c, const Set& S, const std::string& name, float x, float y, float maxw)
{
    const Image& pl = S.extra.w5e.name_pl;
    float sc = 0.86f; while (ws_tw(S, name, sc) > maxw - 70 && sc > 0.5f) sc -= 0.02f;
    const float tw = ws_tw(S, name, sc), h = 40;
    if (pl.ok()) {
        const float pw = std::min(maxw, std::max(220.0f, tw + 78)), cap = std::min(pw * 0.5f, 60.0f);
        const float k = h / float(pl.h), lw = std::min(float(pl.w) * 0.4f, cap / k);   // the flame end kept, the rest stretched (right cap native)
        c.image(pl, 0, 0, lw, float(pl.h), x, y, lw * k, h, 1.0f);
        c.image(pl, lw, 0, pl.w - 2 * 24.0f - lw + 24, float(pl.h), x + lw * k, y, pw - lw * k - 24 * k, h, 1.0f);
        c.image(pl, pl.w - 24.0f, 0, 24, float(pl.h), x + pw - 24 * k, y, 24 * k, h, 1.0f);
        ws5c_ink(c, S, x + 44, y + h * 0.5f + 11 * sc, name, sc, kWs5cTitle);
    } else ws5c_ink(c, S, x, y + h * 0.5f + 11 * sc, name, sc, kWs5cTitle);
    return h;
}
// The Coming next rows' layout (dialog coordinates): each item at the largest size it fits whole on one line, else wrapped on two; the
// whole list a step smaller until every row sits inside the window's inner panel, above the button row (kWs5eNextTop .. kWs5eNextBot)
constexpr float kWs5eNextTop = 116, kWs5eNextBot = 326, kWs5eNextPad = 2, kWs5eNextGap = 2;
struct Ws5eNextRow { Ws5eLines f; float y = 0, h = 0, lh = 0; };
inline std::vector<Ws5eNextRow> ws5e_next_layout(const Set& S, const WsCard& k, float W)
{
    const int n = std::min<int>(7, int(k.lines.size()));
    const float L = 56, R = W - 56, tx = L + 22, tw = R - tx + 8, room = kWs5eNextBot - kWs5eNextTop;
    std::vector<Ws5eNextRow> rows; float need = 0;
    for (float g = 1.0f;; g -= 0.04f) {
        rows.assign(size_t(n), Ws5eNextRow()); need = 0;
        for (int i = 0; i < n; i++) {
            Ws5eNextRow& r = rows[size_t(i)];
            r.f = ws5e_fit_lines(S, ws5c_no_record(k.lines[size_t(i)]), tw, 0.66f * g, 0.58f * g, 1);
            if (r.f.l.size() > 1) {   // one line always, inside its plate: the size that fits it whole
                const std::string one = ws5c_no_record(k.lines[size_t(i)]);
                float sc = 0.58f * g; while (ws_tw(S, one, sc) > tw && sc > 0.3f) sc -= 0.01f;
                r.f.l = { one }; r.f.sc = sc;
            }
            r.lh = 21.5f * (r.f.sc / 0.62f);
            r.h = 2 * kWs5eNextPad + r.lh * std::max<size_t>(1, r.f.l.size());
            need += r.h + (i ? kWs5eNextGap : 0);
        }
        if (need <= room || g < 0.6f) break;
    }
    float y = kWs5eNextTop + std::max(0.0f, (room - need) * 0.5f);
    for (Ws5eNextRow& r : rows) { r.y = y; y += r.h + kWs5eNextGap; }
    return rows;
}
// The "Coming next" card (WsCard kind 1): the next version's items and an OK button
inline void ws5c_paint_next(Canvas& c, const Set& S, const WsCard& k, float count)
{
    const Ws5cArt& w5 = S.extra.w5c; const Extra& ex = S.extra;
    const float W = float(c.w), L = 56, R = W - 56, tx = L + 22, pad = kWs5eNextPad;
    ws5c_heading(c, S, k.title, R - L, 1.0f);
    ws5c_rule(c, S, 30, 106, W - 60);
    const std::vector<Ws5eNextRow> rows = ws5e_next_layout(S, k, W);
    const int n = int(rows.size());
    for (int i = 0; i < n; i++) {
        const Ws5eLines& f = rows[size_t(i)].f;
        const float lh = rows[size_t(i)].lh, rh = rows[size_t(i)].h, y = rows[size_t(i)].y;
        // one row after another: slides in from the left and fades up (count 0 -> 1; settled at 1)
        const float t = ws_ease_out(ws_clamp01(count * 1.8f - i * 0.11f)), dx = -40.0f * (1.0f - t);
        Canvas row; row.make(int(R - L + 80), int(std::ceil(rh)) + 8);
        const float ox = L - 34;
        if (w5.bar_long.ok()) row.image(w5.bar_long, 0, 2, R - L + 70, rh + 1, 0.92f);   // one length for every row (an even column of bars)
        const float my = 2 + pad + lh * 0.5f;   // the first line's middle
        if (ex.arrows_ok()) { const float ah = 18, aw = ex.arrow_r.w * (ah / ex.arrow_r.h); row.image(ex.arrow_r, L - 16 - ox, my - 9, aw, ah, 1.0f); }   // Character Select's yellow arrow
        const std::string& l = k.lines[size_t(i)];
        const size_t colon = l.find(": ");
        const std::string head = colon != std::string::npos && colon < 28 ? l.substr(0, colon + 1) : std::string();
        float b = 2 + pad + lh * 0.5f + 7.5f * (f.sc / 0.62f);
        for (const std::string& s : f.l) { ws5c_rich(row, S, tx - ox, b, s, f.sc, { head }); b += lh; }
        ws5e_blit(c, row, int(std::lround(ox + dx)), int(std::lround(y - 2)), t);
    }
    if (n == 0 && ws5c_sink()) ws5c_sink()->push_back("");
    ws5c_capsules(c, S, W, 352, { { 0, k.act1.empty() ? std::string("OK") : k.act1, 0 } });
}
// The setup body's layout (dialog coordinates): the words a step smaller together until the panel holds them whole, inside its stripes
// (28 px clear of its top and bottom bands), never cut; last_base: the last line's base line (the test keeps its descent in the box)
struct Ws5eSetupFit { Ws5eLines b1, b2; float tx = 0, tw = 0, name_h = 0, l1 = 0, l2 = 0, text_h = 0, content = 0, box_y = 0, box_h = 0, last_base = 0, last_lh = 0; };
inline Ws5eSetupFit ws5e_setup_fit(const Set& S, const WsView& v, float W, float body_top, float face_w)
{
    const WsSetup& s = v.setup;
    const float L = 56, R = W - 56, fh = 104, room = 342 - body_top, bpad = 56;   // 28 px clear of the panel's top and bottom bands
    Ws5eSetupFit F;
    F.tx = L + (face_w > 0 ? face_w + 22 : 2); F.tw = R - F.tx - 6;
    F.name_h = std::clamp(s.step, 1, 8) == 1 && !v.name.empty() ? 46.0f : 0.0f;
    for (float g = 1.0f;; g -= 0.03f) {
        F.b1 = ws5e_fit_lines(S, ws5c_no_record(s.body), F.tw, 0.78f * g, 0.64f * g, 2);
        F.b2 = ws5e_fit_lines(S, ws5c_no_record(s.body2), F.tw, 0.62f * g, 0.54f * g, 2);
        F.l1 = 33.0f * (F.b1.sc / 0.78f); F.l2 = 26.0f * (F.b2.sc / 0.62f);
        F.text_h = F.name_h + F.b1.l.size() * F.l1 + (F.b2.l.empty() ? 0 : 6 + F.b2.l.size() * F.l2);
        F.content = std::max(face_w > 0 ? fh : 0.0f, F.text_h);
        if (F.content + bpad <= room || g < 0.4f) break;
    }
    F.box_h = std::min(room, F.content + bpad); F.box_y = body_top + std::max(0.0f, (room - F.box_h) * 0.5f);
    const float cy = F.box_y + (F.box_h - F.content) * 0.5f, y0 = cy + std::max(0.0f, (F.content - F.text_h) * 0.5f) + F.name_h + F.l1 * 0.72f;
    F.last_base = F.b2.l.empty() ? y0 + (F.b1.l.size() - 1) * F.l1 : y0 + (F.b1.l.size() - 1) * F.l1 + 6 + F.b2.l.size() * F.l2;
    F.last_lh = F.b2.l.empty() ? F.l1 : F.l2;
    return F;
}
// The body's top under the step track (dialog coordinates)
inline float ws5e_body_top(const Set& S) { return S.extra.w5e.chips_ok() ? 156.0f : 118.0f; }
// A guided-setup step (WsSetup, screen 5): the heading on the title plate with this step's brushed numeral at its right, the steps as
// Victory Road chips under the rule, the body in an info panel sized to its words (step 1: whose ghost it is), the take / change / back buttons.
inline void ws5c_paint_setup(Canvas& c, const Set& S, const WsView& v, float count)
{
    const WsSetup& s = v.setup;
    const jpart::Art& a = *S.art; const jpart::MenuA* m = S.menu; const Ws5cArt& w5 = S.extra.w5c;
    const float W = float(c.w), L = 56, R = W - 56, e = ws_ease_out(count);
    std::string head = s.title, step;
    const size_t colon = s.title.find(": ");
    if (colon != std::string::npos) { step = s.title.substr(0, colon); head = s.title.substr(colon + 2); }
    const int steps = std::clamp(s.steps, 1, 8), at = std::clamp(s.step, 1, steps);
    float right = R;
    if (w5.steps_ok() && at <= 5 && !S.extra.w5e.chips_ok()) {   // no step chips: this step's brushed numeral at the heading's right, landing with the count
        const Image& cur = w5.step_no[at - 1];
        const float h = ws_lerp(104, 80, ws_ease_out_back(count)), wd = cur.w * (h / cur.h), cx = R - 34, cy = 60;
        c.image(cur, 0, 0, float(cur.w), float(cur.h), cx - wd / 2 + 3, cy - h / 2 + 4, wd, h, 0.5f * e, jpskin::OVER, 0, 0, 0);
        c.image(cur, cx - wd / 2, cy - h / 2, wd, h, ws_lerp(0.25f, 1.0f, e));
        right = R - 90;
    }
    if (ws5c_sink() && !step.empty()) ws5c_sink()->push_back(step);   // "Step 1 of 4" for the record (the chips and the numeral say it)
    const float body_top = ws5e_body_top(S);
    if (!ws5e_track(c, S, L - 22, R + 22, 116, steps, at, count)) {   // no chips: the Options chevrons (done lit, this one lighting with the count, next grey) and the step in words
        const float cs = 26, cp = 32, cx0 = right - steps * cp;
        for (int i = 0; i < steps; i++) {
            const Image* im = m ? &m->level[std::min(i + 1, 9)] : nullptr;
            if (!im || !im->ok()) continue;
            const float x = cx0 + i * cp, y = 30;
            if (i + 1 < at) c.image(*im, x, y, cs, cs, 1.0f);
            else if (i + 1 == at) {
                c.image(*im, 0, 0, float(im->w), float(im->h), x, y, cs, cs, 1.0f, jpskin::OVER, 0.35f, 0.35f, 0.35f);
                c.image(*im, x, y, cs, cs, 0.25f + 0.75f * e);
                if (a.cursorline.ok()) c.image(a.cursorline, 0, 0, float(a.cursorline.w), 26, x - 10, y + cs - 13, cs + 20, 26, 1.0f - 0.7f * e, jpskin::GLOW);
            } else c.image(*im, 0, 0, float(im->w), float(im->h), x, y, cs, cs, 0.8f, jpskin::OVER, 0.35f, 0.35f, 0.35f);
        }
        if (!step.empty()) { std::vector<std::string>* keep = ws5c_sink(); ws5c_sink() = nullptr; ws5c_ink_r(c, S, right, 86, step, 0.54f, kWs5cGrey); ws5c_sink() = keep; }
        right = cx0 - 10;
    }
    ws5c_heading(c, S, head, right - 60, 0.42f + 0.58f * count);   // the slide-in starts where the plate is still inside the window
    ws5c_rule(c, S, 30, 106, W - 60);
    // the body: step 1 leads with whose ghost it is; the words at the largest size they fit whole
    const bool who = at == 1 && !v.name.empty();
    const float fh = 104;
    float face_w = 0;
    {   Canvas probe; probe.make(1, 1); face_w = who ? ws5e_face(probe, S, v, 0, 0, fh) : 0; }
    const Ws5eSetupFit F = ws5e_setup_fit(S, v, W, body_top, face_w);
    const float tx = F.tx, tw = F.tw, name_h = F.name_h, l1 = F.l1, l2 = F.l2, text_h = F.text_h, content = F.content, box_h = F.box_h, by = F.box_y;
    const Ws5eLines &b1 = F.b1, &b2 = F.b2;
    ws5c_frame(c, S, L - 22, by, R - L + 44, box_h);
    const float cy = by + (box_h - content) * 0.5f;
    if (face_w > 0) ws5e_face(c, S, v, L, cy + (content - fh) * 0.5f, fh);
    float y = cy + std::max(0.0f, (content - text_h) * 0.5f);
    if (who) { ws5e_name(c, S, v.name, tx - 4, y, std::min(tw, 360.0f)); y += name_h; }
    std::vector<std::string> keys = { v.name };
    if (head == "Style") keys.push_back(s.take.size() > 4 ? s.take.substr(4) : std::string());
    y += l1 * 0.72f;
    for (const std::string& l : b1.l) { ws5c_rich(c, S, tx, y, l, b1.sc, keys); y += l1; }
    y += 6 - l1 + l2;
    for (const std::string& l : b2.l) { ws5c_rich(c, S, tx, y, l, b2.sc, {}, true); y += l2; }
    ws5c_capsules(c, S, W, 352, { { 0, s.take, 0 }, { 4, s.change, 1 }, { 1, s.back, 2 } });
}
// The Why? card (screen 4) or a setup step (screen 5) at WsGeom.dialog; count 0..1: the numbers count up, the step lights (deterministic)
inline Pic paint_ws_dialog(const Set& S, const WsView& v, float count)
{
    if (!S.art || !S.art->font.ok() || !S.art->panel_ok() || (v.screen != 4 && v.screen != 5)) return Pic();
    const WsRect r = ws_geom(S, v).dialog;
    if (r.w <= 0 || r.h <= 0) return Pic();
    Canvas c = ws5c_window(S, r.w, r.h);
    count = ws_clamp01(count);
    if (v.screen == 4 && v.card.kind == 1) ws5c_paint_next(c, S, v.card, count);
    else if (v.screen == 4) ws5c_paint_card(c, S, v.card, count);
    else ws5c_paint_setup(c, S, v, count);
    return finish(c, r.x, r.y);
}
inline std::string WsView::key_card() const
{
    std::string k = name + '\x1f' + tags + '\x1f' + level_word + '\x1f' + std::to_string(portrait) + (practice ? "P" : "") + '\x1f' + std::to_string(cat) + std::to_string(focus) +
                    '\x1f' + std::to_string(level) + '\x1f' + std::to_string(int(std::lround(still * 100)));   // lane 5b: the level chevrons, the Still you words
    for (const std::string& c : cats) k += '\x1e' + c;
    return k;
}
inline std::string WsView::key_panel() const
{
    std::string k = rtitle + '\x1f' + std::to_string(scroll) + '\x1f' + std::to_string(focus) + (show_bars ? "B" + bars.situation : std::string());
    for (const WsRow& r : rows) k += '\x1e' + r.label + '\x1d' + r.value + '\x1d' + std::to_string(r.kind) + std::to_string(r.type) + (r.sel ? "S" : "") + (r.dim ? "D" : "") + (r.floor_lo ? "<" : "") + (r.floor_hi ? ">" : "") +
                                          '\x1d' + std::to_string(r.step);   // lane 5b: a slider's end arrow dims at +-3
    if (show_bars) k += bars.ok ? "K" : "";
    if (show_bars) for (int i = 0; i < bars.n; i++)   // lane 5b: the shares' words
        k += '\x1c' + bars.words[i] + '\x1d' + std::to_string(int(std::lround(bars.plain[i] * 100))) + ',' + std::to_string(int(std::lround(bars.edited[i] * 100)));
    return k;
}
inline std::string WsView::key_dialog() const
{
    std::string k = std::to_string(screen) + '\x1f' + card.title + card.big_a + card.big_b + card.act1 + card.act2 + '\x1f' + setup.title + setup.body + setup.body2 + setup.take + setup.change;
    for (const std::string& l : card.lines) k += '\x1e' + l;
    return k;
}
// ---- END GHOST WORKSHOP ----------------------------------------------------------------------------------------------------------------

// ---- the in-fight pieces of Training (they share the one overlay layer with the menu; 1280 x 720 layout space) ---------------------------
// Every one needs its pieces (fight_ok / keys_ok); the caller draws nothing without them (never a drawn stand-in).
inline bool fight_ok(const Set& S) { return S.art && S.art->font.ok() && S.art->panel_ok() && S.art->note[0].ok() && S.art->note[1].ok() && S.art->note[2].ok(); }
inline bool keys_ok(const Set& S) { return S.art && S.art->font.ok() && S.art->guide_ok() && S.art->pad[jpart::PG_CROSS].ok() && S.art->pad[jpart::PG_CIRCLE].ok() && S.extra.keys_ok(); }
constexpr int kKeyH = 39, kKeyY = 720 - kKeyH - 4;   // the key line: the game's guide strip at the foot of the screen
constexpr float kKeyGlyph = 26, kKeySc = 0.75f;
// The position keys (feat_training_opts.cpp): SELECT + [Cross] Start spots [Circle] Close together [Triangle] CPU to me [R1] Save spot
// [Square] Saved spot, on the game's guide strip with its own button glyphs and the words in SpFt (dark, as the game's guide text).
inline Pic paint_keyline(const Set& S)
{
    const jpart::Art& a = *S.art; const Extra& e = S.extra; const jpskin::Painter P(S.art, nullptr);
    struct K { const Image* g; std::string s; };
    const std::vector<K> ks = { { &a.pad[jpart::PG_CROSS], "Start spots" }, { &a.pad[jpart::PG_CIRCLE], "Close together" }, { &e.btn_triangle, "CPU to me" },
                                { &e.btn_r1, "Save spot" }, { &e.btn_square, "Saved spot" } };
    const float sel_w = kKeyGlyph * float(e.btn_select.w) / float(std::max(1, e.btn_select.h));
    float w = 36 + sel_w + 6 + P.tw("+", kKeySc) + 18;
    for (const K& k : ks) w += kKeyGlyph + 6 + P.tw(k.s, kKeySc) + 24;
    w += 12;
    Canvas c; c.make(int(w), kKeyH);
    const float lw = 32, rw = 32;
    c.image(a.guide[0], 0, 0, lw, kKeyH, 1.0f); c.image(a.guide[1], lw, 0, w - lw - rw, kKeyH, 1.0f); c.image(a.guide[2], w - rw, 0, rw, kKeyH, 1.0f);
    const float gy = (kKeyH - kKeyGlyph) / 2, base = 28;
    float x = 36;
    c.image(e.btn_select, x, gy, sel_w, kKeyGlyph, 1.0f); x += sel_w + 6;
    c.text(a.font, x, base, "+", kKeySc, 24, 24, 24, 1.0f); x += P.tw("+", kKeySc) + 18;
    for (const K& k : ks) {
        c.image(*k.g, x, gy, kKeyGlyph, kKeyGlyph, 1.0f); x += kKeyGlyph + 6;
        c.text(a.font, x, base, k.s, kKeySc, 24, 24, 24, 1.0f); x += P.tw(k.s, kKeySc) + 24;
    }
    return finish(c, int(640 - w / 2), kKeyY);
}
// A short message ("Positions saved", "No saved positions"): the game's notice window (its save / load box) with the words in SpFt, centred
// near the top where the former one was.
inline Pic paint_toast(const Set& S, const std::string& text)
{
    const jpart::Art& a = *S.art; const jpskin::Painter P(S.art, nullptr);
    const float sc = 0.8f; const int H = 64, W = std::min(1220, int(P.tw(text, sc)) + 64);
    Canvas c; c.make(W, H);
    const float k = H / 228.0f, cw = 64 * k;
    c.image(a.note[0], 0, 0, cw, float(H), 1.0f); c.image(a.note[1], cw, 0, W - 2 * cw, float(H), 1.0f); c.image(a.note[2], W - cw, 0, cw, float(H), 1.0f);
    c.text(a.font, (W - P.tw(text, sc)) / 2, H / 2.0f + 9, text, sc, 255, 255, 255, 1.0f);
    return finish(c, (1280 - W) / 2, 104);
}
// The Training readout (jsp_train_readout.h: damage / combo, and both sides' health and stamina): two lines right-aligned in a small pause
// panel at the top right, in SpFt.
constexpr int kReadRight = 1274, kReadY = 3, kReadH = 46;
constexpr float kReadSc = 0.5f;
inline Pic paint_readout(const Set& S, const std::string& l1, const std::string& l2)
{
    const jpart::Art& a = *S.art; const jpskin::Painter P(S.art, nullptr);
    const float w1 = P.tw(l1, kReadSc), w2 = P.tw(l2, kReadSc);
    const int W = int(std::max(w1, w2)) + 28;
    Canvas c; c.make(W, kReadH);
    panel(c, a, 0, 0, float(W), float(kReadH), 18, 1.0f);
    c.text(a.font, W - 14 - w1, 20, l1, kReadSc, 255, 255, 255, 1.0f);
    c.text(a.font, W - 14 - w2, 38, l2, kReadSc, 255, 255, 255, 1.0f);
    return finish(c, kReadRight - W, kReadY);
}

// ---- the "Training Mode" row label of the Battle Modes page (300 x 43 DXT5, a light and a dark one, as the game's row labels) ----------------
// UTF-8 text folded to ASCII (SpFt and the reader are ASCII): the Latin-1 letters of the menu languages lose their accent; anything else '?'
inline std::string ascii_fold(const std::string& s)
{
    static const char* const lat = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTsaaaaaaaceeeeiiiidnooooo/ouuuuyty";   // U+00C0 .. U+00FF
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x80) { o += char(c); continue; }
        if ((c == 0xC3) && i + 1 < s.size()) { const unsigned char d = (unsigned char)s[i + 1]; if (d >= 0x80 && d <= 0xBF) { o += lat[d - 0x80]; i++; continue; } }
        while (i + 1 < s.size() && ((unsigned char)s[i + 1] & 0xC0) == 0x80) i++;
        o += '?';
    }
    return o;
}
constexpr int kLabW = 300, kLabH = 43;      // a Battle Modes / top page row label (300 x 43 DXT5)
constexpr int kTitleW = 512, kTitleH = 64;  // the page-1 title ("Battle Modes", 512 x 64 DXT5)
constexpr int kMarkW = 1024, kMarkH = 128;  // the help bar's watermark (1024 x 128 DXT5)
// The menu pictures the port adds to the game's main menu, drawn in SpFt and styled like the game's own pictures of the same kind (measured on
// the port's former pictures, which were made to match the game's; no pixel of the game's is kept): letters leaning right, heavier, narrowed.
//   LIGHT  a row label, not selected: white-to-grey letters in a ~2.6 px black rim (cap ~25 px, base line y 30, left x 13);
//   DARK   a row label, selected: black letters in a ~3 px soft white glow;
//   TITLE  the page title: gold-to-orange letters in a dark brown rim (cap ~30 px, base line y 42, left x 6);
//   MARK   the help bar's watermark: flat grey (156, 158, 156) at alpha 26, cap ~56 px, right edge x 1003, base line y 83.
enum Style { LIGHT, DARK, TITLE, MARK };
struct StyleSpec { int W, H; float left, base, cap, cond, weight, rim; bool right; };
inline StyleSpec style_spec(int st)
{
    switch (st) {
    case TITLE: return { kTitleW, kTitleH, 6, 42, 30, 0.88f, 2.0f, 3.0f, false };
    case MARK: return { kMarkW, kMarkH, 0, 83, 56, 0.88f, 3.0f, 0.0f, true };
    case DARK: return { kLabW, kLabH, 13, 30, 25, 0.88f, 2.0f, 3.0f, false };
    default: return { kLabW, kLabH, 13, 30, 25, 0.88f, 2.0f, 2.6f, false };
    }
}
// Straight RGBA (W x H of the style), rows top to bottom; empty (all zero) when the font is missing.
inline std::vector<uint8_t> styled_rgba(const jpart::Font& f, const std::string& text, int st)
{
    const StyleSpec S = style_spec(st);
    const int W = S.W, H = S.H;
    std::vector<uint8_t> out(size_t(W) * H * 4, 0);
    if (!f.ok() || f.cap <= 0) return out;
    const std::string t = ascii_fold(text);
    const float k = 0.2f;                                        // the slant (tan)
    const float pad = S.weight + S.rim + k * S.cap + 10.0f;      // room for the slant, the weight and the rim, and a margin
    float sc = S.cap / float(f.cap);
    const float maxw = W - S.left - pad - (S.right ? 21.0f : 0.0f);
    if (f.width(t, sc) * S.cond > maxw) sc = maxw / (f.width(t, 1.0f) * S.cond);
    const float tw = f.width(t, sc) * S.cond;
    const float left = S.right ? 1003.0f - tw - k * S.cap : S.left;   // MARK: right-aligned as the former watermark
    // draw upright into a wider canvas, then condense and shear by rows: x' = left + (x - left) * cond + k (base - y)
    Canvas up; up.make(int(W / S.cond) + 64, H);
    up.text(f, left, S.base, t, sc, 255, 255, 255, 1.0f);
    std::vector<float> cov(size_t(W) * H, 0.0f);
    for (int y = 0; y < H; y++) {
        const float sh = k * (S.base - y - 0.5f);
        for (int x = 0; x < W; x++) {
            const float sx = left + (x - sh - left) / S.cond, fx = sx - std::floor(sx); const int ix = int(std::floor(sx));
            auto at = [&](int xx) { return (xx < 0 || xx >= up.w) ? 0.0f : up.c[(size_t(y) * up.w + xx) * 4 + 3]; };
            cov[size_t(y) * W + x] = at(ix) * (1 - fx) + at(ix + 1) * fx;
        }
    }
    auto dilate = [&](const std::vector<float>& s, float r) {   // max over a disc of radius r, soft edge
        std::vector<float> o(s.size(), 0.0f); const int R = int(std::ceil(r));
        for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
            float best = 0;
            for (int dy = -R; dy <= R && best < 1.0f; dy++) for (int dx = -R; dx <= R; dx++) {
                const int xx = x + dx, yy = y + dy; if (xx < 0 || yy < 0 || xx >= W || yy >= H) continue;
                const float v = s[size_t(yy) * W + xx]; if (v <= best) continue;
                const float d = std::sqrt(float(dx * dx + dy * dy)), wgt = std::clamp(r + 0.5f - d, 0.0f, 1.0f);
                best = std::max(best, v * wgt);
            }
            o[size_t(y) * W + x] = best;
        }
        return o;
    };
    const std::vector<float> body = dilate(cov, S.weight);
    const std::vector<float> rim = S.rim > 0 ? dilate(body, S.rim) : std::vector<float>();
    const float top = S.base - S.cap, span = S.cap;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const size_t i = size_t(y) * W + x;
        const float b = body[i], r = rim.empty() ? 0.0f : rim[i];
        const float g = std::clamp((y - top) / span, 0.0f, 1.0f);   // 0 at the top of the capitals, 1 at the base line
        float R = 0, G = 0, B = 0, a = 0;
        if (st == LIGHT) { a = std::max(b, r); const float l = (251.0f + (189.0f - 251.0f) * g) * (a > 0 ? b / a : 0); R = G = B = l; }
        else if (st == DARK) { const float gl = r * 0.85f; a = std::max(b, gl); const float l = a > 0 ? 255.0f * (gl * (1 - b)) / a : 0; R = G = B = l; }
        else if (st == TITLE) {
            a = std::max(b, r); const float m = a > 0 ? b / a : 0;
            const float lr = 240 + (195 - 240) * g, lg = 196 + (110 - 196) * g, lb = 40 + (6 - 40) * g;   // gold at the top, orange at the base
            R = lr * m + 90 * (1 - m); G = lg * m + 36 * (1 - m); B = lb * m + 8 * (1 - m);                // the dark brown rim
        } else { a = b * (26.0f / 255.0f); R = 156; G = 158; B = 156; }
        if (a <= 0) continue;
        uint8_t* o = &out[i * 4];
        o[0] = uint8_t(std::clamp(R, 0.0f, 255.0f) + 0.5f); o[1] = uint8_t(std::clamp(G, 0.0f, 255.0f) + 0.5f); o[2] = uint8_t(std::clamp(B, 0.0f, 255.0f) + 0.5f);
        o[3] = uint8_t(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    return out;
}
// STYLE A: the same pictures set in the game's own cut-out faces (LIGHT chrome, DARK chrome selected, TITLE gold); empty when the face is
// not there or for MARK (the caller then uses styled_rgba).
inline std::vector<uint8_t> face_rgba(const jlface::Faces& F, const std::string& text, int st)
{
    if (st == MARK) return {};
    const jlface::Face& f = st == TITLE ? F.gold : st == DARK ? F.on : F.off;
    const StyleSpec S = style_spec(st);
    const jlface::Label L = jlface::render_fit(f, ascii_fold(text), S.cap, S.W - S.left - 12.0f);
    if (!L.ok()) return {};
    Canvas c; c.make(S.W, S.H);
    c.image(L.img, S.left - L.left, S.base - L.base, float(L.img.w), float(L.img.h), 1.0f);
    std::vector<uint8_t> out; c.straight(out);
    return out;
}
// A row label: light (not selected) or dark (selected).
inline std::vector<uint8_t> label_rgba(const jpart::Font& f, const std::string& text, bool dark) { return styled_rgba(f, text, dark ? DARK : LIGHT); }
// DXT5 (BC3) encoder for the label: per 4 x 4 block, alpha by its min / max (8 levels), colour by the min / max luminance of the visible pixels
// (4 levels). The label is grey only, so the end points on the grey axis lose nothing that matters. Output: bw * bh * 16 bytes, blocks in rows.
inline uint16_t to565(int r, int g, int b) { return uint16_t((std::clamp(r, 0, 255) >> 3) << 11 | (std::clamp(g, 0, 255) >> 2) << 5 | (std::clamp(b, 0, 255) >> 3)); }
inline std::vector<uint8_t> dxt5_encode(const std::vector<uint8_t>& rgba, int w, int h)
{
    const int bw = (w + 3) / 4, bh = (h + 3) / 4;
    std::vector<uint8_t> o(size_t(bw) * bh * 16, 0);
    if (rgba.size() < size_t(w) * h * 4) return o;
    for (int by = 0; by < bh; by++) for (int bx = 0; bx < bw; bx++) {
        uint8_t px[16][4] = {};
        for (int i = 0; i < 16; i++) { const int x = std::min(bx * 4 + (i & 3), w - 1), y = std::min(by * 4 + (i >> 2), h - 1); std::copy_n(&rgba[(size_t(y) * w + x) * 4], 4, px[i]); }
        uint8_t* b = &o[(size_t(by) * bw + bx) * 16];
        // alpha: a0 > a1 (8-level mode)
        int amin = 255, amax = 0;
        for (auto& p : px) { amin = std::min<int>(amin, p[3]); amax = std::max<int>(amax, p[3]); }
        if (amax == amin) { if (amax < 255) amax++; else amin--; }
        b[0] = uint8_t(amax); b[1] = uint8_t(amin);
        uint8_t apal[8] = { uint8_t(amax), uint8_t(amin) };
        for (int i = 1; i < 7; i++) apal[i + 1] = uint8_t(((7 - i) * amax + i * amin) / 7);
        uint64_t abits = 0;
        for (int i = 0; i < 16; i++) { int best = 0, bd = 1 << 30; for (int k = 0; k < 8; k++) { const int d = std::abs(int(apal[k]) - px[i][3]); if (d < bd) { bd = d; best = k; } } abits |= uint64_t(best) << (3 * i); }
        for (int i = 0; i < 6; i++) b[2 + i] = uint8_t(abits >> (8 * i));
        // colour: the brightest and darkest visible pixels as the end points (c0 > c1: four levels)
        int lo = 1 << 30, hi = -1; const uint8_t *pl = px[0], *ph = px[0];
        for (auto& p : px) { if (p[3] < 8) continue; const int l = p[0] * 2 + p[1] * 4 + p[2]; if (l < lo) { lo = l; pl = p; } if (l > hi) { hi = l; ph = p; } }
        uint16_t c0 = to565(ph[0], ph[1], ph[2]), c1 = to565(pl[0], pl[1], pl[2]);
        if (c0 < c1) std::swap(c0, c1);
        uint32_t idx = 0;
        if (c0 != c1) {
            uint8_t cs[4][3]; jpart::rgb565(c0, cs[0]); jpart::rgb565(c1, cs[1]);
            for (int k = 0; k < 3; k++) { cs[2][k] = uint8_t((2 * cs[0][k] + cs[1][k]) / 3); cs[3][k] = uint8_t((cs[0][k] + 2 * cs[1][k]) / 3); }
            for (int i = 0; i < 16; i++) {
                int best = 0, bd = 1 << 30;
                for (int k = 0; k < 4; k++) { int d = 0; for (int q = 0; q < 3; q++) d += (cs[k][q] - px[i][q]) * (cs[k][q] - px[i][q]); if (d < bd) { bd = d; best = k; } }
                idx |= uint32_t(best) << (2 * i);
            }
        }
        b[8] = uint8_t(c0); b[9] = uint8_t(c0 >> 8); b[10] = uint8_t(c1); b[11] = uint8_t(c1 >> 8);
        b[12] = uint8_t(idx); b[13] = uint8_t(idx >> 8); b[14] = uint8_t(idx >> 16); b[15] = uint8_t(idx >> 24);
    }
    return o;
}

}  // namespace jptskin

#endif
