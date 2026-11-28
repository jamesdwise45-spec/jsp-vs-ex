// ENHANCEMENT (online menu drawing groundwork; nothing calls it yet): reads the game's own art for the online pages of the round-2 design
// (comic strips, manga-page art, title slab, tab plates, room plates, signal bars, Host plate, person icons, burst, hero picture, legend
// capsule and a few more button glyphs) from the player's installed archives at run time, with the reader of the after-match menu
// (jsp_pick_art.h: CPK, $CMP, STPK, SRD, DXT1 / DXT5 / ARGB8). The pictures are decoded into memory only: nothing is written to disk or to
// a log, and the repository ships no game data, only the names below. Header only and pure; host-tested by installer/tools/ui_skin_test.cpp
// with synthetic packages.
//
// Every piece may be missing (another disc, a damaged file, a format the reader does not know): the loader then leaves that piece empty,
// the page draws its flat shape instead (jpui::draw_piece, jsp_ui_backdrop.h), and the loader adds exactly ONE line to `log` for the whole
// set, naming what it could not read. Malformed data is refused by the reader's checks; anything thrown (std::bad_alloc) is caught here
// and reported in the same line.
//
// Where the pieces are (all under <disc>/PS3_GAME/USRDIR/data/PS3; a package "X_m.pak" holds the .srd headers, its twin "X_v.pak" the
// .srdv pixels, nested the same way):
//   partition_op_progress_ps3.cpk
//     progress/bg/progress_bg_ALL_m.pak > common_bg_ALL_m.pak > common_bg.srd: comic_up_002, comic_dn_002 (the Online yellow), bg_000, bg_deco_000
//     progress/title/progress_scene_title_ALL_m.pak > title_bg_ALL_m.pak > title_bg.srd: title_bg_ef_{l,r}_{up,md,dn}, title_bg_side_r
//     progress/mainmenu/progress_scene_mainmenu_US_m.pak > mainmenu_US_m.pak > main_img_US.srd: main_img_ef_000, main_img_00{1,2,3,5,6,7,8}, main_chara_001
//     progress/online/battle/progress_scene_online_battle_US_m.pak >
//       online_common_set_US_m.pak > online_title_US_m.pak > online_title_US.srd: main_title_bar_000
//       online_common_set_US_m.pak > online_match_setumei_US_m.pak > match_setumei_US.srd: subtitle_tx_000 (the ghost "Online Battle")
//       online_room_US_m.pak > online_room_US.srd: pl_000..005 (room plates), player_icon_000..003, host_tx_000, denpa_pl_000, denpa_memori_000..004
//       online_kensaku_kekka_US_m.pak > online_kensaku_kekka_US.srd: human_s_000/001, human_l_000/001
//       online_room_create_US_m.pak > online_room_create_US.srd: yazirusi_000 (the value arrow)
//     progress/online/battle/progress_scene_online_battle_ALL_m.pak >
//       online_common_set_ALL_m.pak > online_match_tab_ALL_m.pak > match_tab.srd: pl_000..003 (tab plates: 0/1 off, 2/3 on)
//       online_shougou_ALL_m.pak > shougou.srd: 06_sys_l1, 09_sys_r1
//   partition_op_game_ps3.cpk
//     game/resident/game_resident_ALL_m.pak > game_window_m.pak > guide.srd: ja_guide_000..002 (the dark legend capsule)
//     game/resident/game_resident_ALL_m.pak > pad_texture.srd: 04_sys_triangle, 03_sys_square, 01_sys_start, 05_sys_cross, 02_sys_circle
#ifndef JSP_ONLINE_ART_H
#define JSP_ONLINE_ART_H

#include "jsp_pick_art.h"

#include <map>
#include <exception>
#include <new>
#include <string>
#include <vector>

namespace jponl {

using jpart::Bytes;
using jpart::Image;

enum Piece {
    COMIC_UP, COMIC_DN, PAGE_TILE, BG_DECO,
    EF_R_UP, EF_R_MD, EF_R_DN, EF_L_UP, EF_L_MD, EF_L_DN, SIDE_R,
    BURST, HERO_1, HERO_2, HERO_ONLINE, HERO_5, HERO_7, HERO_8, CHARA,
    TITLE_BAR, GHOST,
    TAB_0, TAB_1, TAB_2, TAB_3,
    ROOM_0, ROOM_1, ROOM_2, ROOM_3, ROOM_4, ROOM_5,
    HOST, SIGNAL_PL, SIGNAL_0, SIGNAL_1, SIGNAL_2, SIGNAL_3, SIGNAL_4,
    PERSON_ON, PERSON_OFF, PERSON_L_ON, PERSON_L_OFF,
    ARROW, PAD_L1, PAD_R1,
    LEGEND_L, LEGEND_M, LEGEND_R, PAD_TRIANGLE, PAD_SQUARE, PAD_START,
    HERO_6, PLAYER_ICON_0, PLAYER_ICON_1, PLAYER_ICON_2, PLAYER_ICON_3, PAD_CROSS, PAD_CIRCLE,   // round 3 (layout B)
    N_PIECES
};

constexpr const char* kProgress = "partition_op_progress_ps3.cpk";
constexpr const char* kGame = "partition_op_game_ps3.cpk";
struct Spec { int id; const char* cpk; const char* pak; const char* chain; const char* srd; const char* tex; };
// Grouped by package (each package is read once); `chain` = nested packages inside `pak`, '>' separated ("" = none).
inline const std::vector<Spec>& specs()
{
    static const char* const BG = "progress/bg/progress_bg_ALL_m.pak";
    static const char* const TI = "progress/title/progress_scene_title_ALL_m.pak";
    static const char* const MM = "progress/mainmenu/progress_scene_mainmenu_US_m.pak";
    static const char* const OU = "progress/online/battle/progress_scene_online_battle_US_m.pak";
    static const char* const OA = "progress/online/battle/progress_scene_online_battle_ALL_m.pak";
    static const char* const GR = "game/resident/game_resident_ALL_m.pak";
    static const std::vector<Spec> s = {
        { COMIC_UP, kProgress, BG, "common_bg_ALL_m.pak", "common_bg.srd", "comic_up_002.png" },
        { COMIC_DN, kProgress, BG, "common_bg_ALL_m.pak", "common_bg.srd", "comic_dn_002.png" },
        { PAGE_TILE, kProgress, BG, "common_bg_ALL_m.pak", "common_bg.srd", "bg_000.png" },
        { BG_DECO, kProgress, BG, "common_bg_ALL_m.pak", "common_bg.srd", "bg_deco_000.png" },
        { EF_R_UP, kProgress, TI, "title_bg_ALL_m.pak", "title_bg.srd", "title_bg_ef_r_up.png" },
        { EF_R_MD, kProgress, TI, "title_bg_ALL_m.pak", "title_bg.srd", "title_bg_ef_r_md.png" },
        { EF_R_DN, kProgress, TI, "title_bg_ALL_m.pak", "title_bg.srd", "title_bg_ef_r_dn.png" },
        { EF_L_UP, kProgress, TI, "title_bg_ALL_m.pak", "title_bg.srd", "title_bg_ef_l_up.png" },
        { EF_L_MD, kProgress, TI, "title_bg_ALL_m.pak", "title_bg.srd", "title_bg_ef_l_md.png" },
        { EF_L_DN, kProgress, TI, "title_bg_ALL_m.pak", "title_bg.srd", "title_bg_ef_l_dn.png" },
        { SIDE_R, kProgress, TI, "title_bg_ALL_m.pak", "title_bg.srd", "title_bg_side_r.png" },
        { BURST, kProgress, MM, "mainmenu_US_m.pak", "main_img_US.srd", "main_img_ef_000.png" },
        { HERO_1, kProgress, MM, "mainmenu_US_m.pak", "main_img_US.srd", "main_img_001.png" },
        { HERO_2, kProgress, MM, "mainmenu_US_m.pak", "main_img_US.srd", "main_img_002.png" },
        { HERO_ONLINE, kProgress, MM, "mainmenu_US_m.pak", "main_img_US.srd", "main_img_003.png" },
        { HERO_5, kProgress, MM, "mainmenu_US_m.pak", "main_img_US.srd", "main_img_005.png" },
        { HERO_6, kProgress, MM, "mainmenu_US_m.pak", "main_img_US.srd", "main_img_006.png" },
        { HERO_7, kProgress, MM, "mainmenu_US_m.pak", "main_img_US.srd", "main_img_007.png" },
        { HERO_8, kProgress, MM, "mainmenu_US_m.pak", "main_img_US.srd", "main_img_008.png" },
        { CHARA, kProgress, MM, "mainmenu_US_m.pak", "main_img_US.srd", "main_chara_001.png" },
        { TITLE_BAR, kProgress, OU, "online_common_set_US_m.pak>online_title_US_m.pak", "online_title_US.srd", "main_title_bar_000.png" },
        { GHOST, kProgress, OU, "online_common_set_US_m.pak>online_match_setumei_US_m.pak", "match_setumei_US.srd", "subtitle_tx_000.png" },
        { ROOM_0, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "pl_000.png" },
        { ROOM_1, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "pl_001.png" },
        { ROOM_2, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "pl_002.png" },
        { ROOM_3, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "pl_003.png" },
        { ROOM_4, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "pl_004.png" },
        { ROOM_5, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "pl_005.png" },
        { PLAYER_ICON_0, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "player_icon_000.png" },
        { PLAYER_ICON_1, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "player_icon_001.png" },
        { PLAYER_ICON_2, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "player_icon_002.png" },
        { PLAYER_ICON_3, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "player_icon_003.png" },
        { HOST, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "host_tx_000.png" },
        { SIGNAL_PL, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "denpa_pl_000.png" },
        { SIGNAL_0, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "denpa_memori_000.png" },
        { SIGNAL_1, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "denpa_memori_001.png" },
        { SIGNAL_2, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "denpa_memori_002.png" },
        { SIGNAL_3, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "denpa_memori_003.png" },
        { SIGNAL_4, kProgress, OU, "online_room_US_m.pak", "online_room_US.srd", "denpa_memori_004.png" },
        { PERSON_ON, kProgress, OU, "online_kensaku_kekka_US_m.pak", "online_kensaku_kekka_US.srd", "human_s_000.png" },
        { PERSON_OFF, kProgress, OU, "online_kensaku_kekka_US_m.pak", "online_kensaku_kekka_US.srd", "human_s_001.png" },
        { PERSON_L_ON, kProgress, OU, "online_kensaku_kekka_US_m.pak", "online_kensaku_kekka_US.srd", "human_l_000.png" },
        { PERSON_L_OFF, kProgress, OU, "online_kensaku_kekka_US_m.pak", "online_kensaku_kekka_US.srd", "human_l_001.png" },
        { ARROW, kProgress, OU, "online_room_create_US_m.pak", "online_room_create_US.srd", "yazirusi_000.png" },
        { TAB_0, kProgress, OA, "online_common_set_ALL_m.pak>online_match_tab_ALL_m.pak", "match_tab.srd", "pl_000.png" },
        { TAB_1, kProgress, OA, "online_common_set_ALL_m.pak>online_match_tab_ALL_m.pak", "match_tab.srd", "pl_001.png" },
        { TAB_2, kProgress, OA, "online_common_set_ALL_m.pak>online_match_tab_ALL_m.pak", "match_tab.srd", "pl_002.png" },
        { TAB_3, kProgress, OA, "online_common_set_ALL_m.pak>online_match_tab_ALL_m.pak", "match_tab.srd", "pl_003.png" },
        { PAD_L1, kProgress, OA, "online_shougou_ALL_m.pak", "shougou.srd", "06_sys_l1.png" },
        { PAD_R1, kProgress, OA, "online_shougou_ALL_m.pak", "shougou.srd", "09_sys_r1.png" },
        { LEGEND_L, kGame, GR, "game_window_m.pak", "guide.srd", "ja_guide_000.png" },
        { LEGEND_M, kGame, GR, "game_window_m.pak", "guide.srd", "ja_guide_001.png" },
        { LEGEND_R, kGame, GR, "game_window_m.pak", "guide.srd", "ja_guide_002.png" },
        { PAD_TRIANGLE, kGame, GR, "", "pad_texture.srd", "04_sys_triangle.png" },
        { PAD_SQUARE, kGame, GR, "", "pad_texture.srd", "03_sys_square.png" },
        { PAD_START, kGame, GR, "", "pad_texture.srd", "01_sys_start.png" },
        { PAD_CROSS, kGame, GR, "", "pad_texture.srd", "05_sys_cross.png" },
        { PAD_CIRCLE, kGame, GR, "", "pad_texture.srd", "02_sys_circle.png" },
    };
    return s;
}
inline const char* piece_name(int p)
{
    for (const Spec& s : specs()) if (s.id == p) return s.tex;
    return "?";
}

// The plain bytes of one CPK entry. CpkSource reads them through the mods loader's Io (jpart::DirIo: the disc copy's folder); tests give
// their own source with synthetic packages.
class Source {
public:
    virtual ~Source() = default;
    virtual bool entry(const std::string& cpk, const std::string& path, Bytes& out, std::string& why) = 0;
};
class CpkSource : public Source {
public:
    explicit CpkSource(jmods::Io& io) : io_(io) {}
    bool entry(const std::string& cpk, const std::string& path, Bytes& out, std::string& why) override
    {
        auto it = a_.find(cpk);
        if (it == a_.end()) it = a_.emplace(cpk, jmods::load_archive(io_, cpk)).first;
        if (it->second.rows.empty()) { why = cpk + ": " + (it->second.err.empty() ? "no entries" : it->second.err); return false; }
        if (!jpart::cpk_get(io_, it->second, path, out)) { why = path + ": not read"; return false; }
        return true;
    }
private:
    jmods::Io& io_;
    std::map<std::string, jmods::Archive> a_;
};

struct OnlineArt {
    Image im[N_PIECES];
    bool has(int p) const { return p >= 0 && p < N_PIECES && im[p].ok(); }
    const Image* get(int p) const { return has(p) ? &im[p] : nullptr; }
    int count() const { int n = 0; for (const Image& i : im) n += i.ok(); return n; }
    size_t bytes() const { size_t n = 0; for (const Image& i : im) n += i.px.size(); return n; }
};

inline std::string v_name(std::string n)   // the pixel twin of a header package or SRD
{
    const size_t k = n.rfind("_m.pa");
    if (k != std::string::npos) n.replace(k, 5, "_v.pa");
    else if (n.size() > 4 && n.compare(n.size() - 4, 4, ".srd") == 0) n += "v";
    return n;
}

// The most the loader holds at once (packages being read plus the pictures kept). The reader caps single items (64 MB raw, 256 MB per
// decoded $CMP); this caps the total, so a crafted or damaged package cannot make the loader hold gigabytes. The real set needs far less.
inline constexpr size_t kReadBudget = size_t(256) << 20;

// Reads every piece it can (slow part: a few packages of a few MB decompressed; call it off the main thread). `log` gets one line.
inline OnlineArt load_online_art(Source& src, std::vector<std::string>& log, size_t budget = kReadBudget)
{
    OnlineArt art;
    std::vector<std::string> notes;   // "<what>: <why>" per failed package or picture
    const std::string over = "over the " + std::to_string(budget >> 20) + " MB read budget";
    try {
        std::string top_key;
        Bytes top_m, top_v;
        bool top_ok = false;
        std::string top_why;
        std::map<std::string, std::pair<Bytes, Bytes>> nest;   // decoded nested packages of the current top package, by chain prefix
        std::string grp_key;
        Bytes srd, srdv;
        bool grp_ok = false;
        std::vector<std::string> grp_missing;
        auto held = [&]() {
            size_t n = top_m.size() + top_v.size() + srd.size() + srdv.size() + art.bytes();
            for (const auto& kv : nest) n += kv.second.first.size() + kv.second.second.size();
            return n;
        };
        auto flush = [&]() {
            if (!grp_missing.empty()) {
                std::string n;
                for (const std::string& m : grp_missing) n += (n.empty() ? "" : " ") + m;
                notes.push_back(n);
            }
            grp_missing.clear();
        };
        for (const Spec& s : specs()) {
            const std::string tk = std::string(s.cpk) + "|" + s.pak;
            if (tk != top_key) {
                top_key = tk; nest.clear(); top_m.clear(); top_v.clear(); top_why.clear();
                top_ok = src.entry(s.cpk, s.pak, top_m, top_why) && src.entry(s.cpk, v_name(s.pak), top_v, top_why);
                if (top_ok && held() > budget) { top_ok = false; top_why = over; }
                if (!top_ok) { notes.push_back(std::string(s.pak) + ": " + top_why); top_m = Bytes(); top_v = Bytes(); }
            }
            const std::string gk = tk + "|" + s.chain + "|" + s.srd;
            if (gk != grp_key) {
                flush();
                grp_key = gk; srd.clear(); srdv.clear(); grp_ok = false;
                if (top_ok) {
                    const Bytes* pm = &top_m;
                    const Bytes* pv = &top_v;
                    std::string prefix, chain = s.chain, why;
                    bool ok = true;
                    for (size_t a = 0; ok && !chain.empty() && a <= chain.size();) {
                        const size_t b = std::min(chain.find('>', a), chain.size());
                        const std::string name = chain.substr(a, b - a);
                        prefix += ">" + name;
                        auto it = nest.find(prefix);
                        if (it == nest.end()) {
                            std::pair<Bytes, Bytes> p;
                            if (!jpart::stpk_get(*pm, name, p.first) || !jpart::stpk_get(*pv, v_name(name), p.second)) { ok = false; why = name + ": not found"; break; }
                            it = nest.emplace(prefix, std::move(p)).first;
                            if (held() > budget) { nest.erase(it); ok = false; why = name + ": " + over; break; }
                        }
                        pm = &it->second.first; pv = &it->second.second;
                        a = b + 1;
                    }
                    if (ok && (!jpart::stpk_get(*pm, s.srd, srd) || !jpart::stpk_get(*pv, v_name(s.srd), srdv))) { ok = false; why = std::string(s.srd) + ": not found"; }
                    if (ok && held() > budget) { ok = false; why = std::string(s.srd) + ": " + over; srd = Bytes(); srdv = Bytes(); }
                    grp_ok = ok;
                    if (!ok) notes.push_back(why);
                }
            }
            if (!grp_ok) continue;   // the package's own note says why
            art.im[s.id] = jpart::srd_image(srd, srdv, s.tex);
            if (!art.im[s.id].ok()) { art.im[s.id] = Image(); grp_missing.push_back(std::string(s.tex) + " (not decoded)"); }
            else if (held() > budget) { art.im[s.id] = Image(); grp_missing.push_back(std::string(s.tex) + " (" + over + ")"); }
        }
        flush();
    } catch (const std::bad_alloc&) {
        notes.push_back("stopped: out of memory");
    } catch (const std::exception& e) {
        notes.push_back(std::string("stopped: ") + e.what());
    } catch (...) {   // a Source may throw anything: the promise of one line still holds
        notes.push_back("stopped: unknown error");
    }
    std::string line = "online art: " + std::to_string(art.count()) + " of " + std::to_string(int(N_PIECES)) + " pieces from the game data";
    if (!notes.empty()) {
        std::string n;
        for (const std::string& x : notes) n += (n.empty() ? "" : "; ") + x;
        if (n.size() > 600) n = n.substr(0, 597) + "...";
        line += "; the rest are drawn as flat shapes (" + n + ")";
    }
    log.push_back(line);
    return art;
}
inline OnlineArt load_online_art(jmods::Io& io, std::vector<std::string>& log, size_t budget = kReadBudget)
{
    CpkSource s(io);
    return load_online_art(s, log, budget);
}

}  // namespace jponl

#endif
