// Host test of the online menus, layout B (installer/port/jsp/jsp_online_menu_layout.h, _settings.h, _flow.h, _paint.h; JSP_ONLINE_MENU_B=1):
//   - layout: the tab component's 9-slice numbers and row geometry against r3.py's own measurements (DESIGN-R3.md section 2), rows that fit at
//     1920x1080 and 2560x1080 (the centred 16:9 box), the tile grid and plates;
//   - the tab margins MEASURED from the plates as r3.py measure does (label ink against the plate's solid alpha, row by row and column by
//     column), on a synthetic brush plate whose solid part is exactly the core (the worst case), with a synthetic heavy font: >= 32 px each
//     side and >= 14 px top and bottom at 1080p, the same in proportion at 720p and 2560x1080;
//   - the controller flow per screen (spec section 4) and the hand-off decisions (Quick Play, Ranked, Create, Search, a room, a code, Direct);
//   - the settings page against the old Port Settings page: the same keys written for the same choices, saved when you leave, never thrown away;
//   - switch-off identity: JSP_ONLINE_MENU_B off (the default), another disc or the game's online off installs nothing; the filter's closed
//     path passes every report unchanged until a page was open;
//   - the glue's decisions (jsp_online_menu_gate.h) driven like the pad filter with a fake game: held buttons hidden after a close, input
//     dropped until the page is shown, the hub closed by a drive it did not start or by the main list going away, the join target given up;
//   - the review fixes in the flow: idle leave on every screen, Join with Code asking the server, Restore keeping the Direct IP address;
//   - the painter: every screen painted (no art, no game font) at 1920x1080 and 2560x1080, opaque, the dialog base blurred once.
// Synthetic data only: no game files; nothing is written unless asked:
//   online_menu_test --render OUTDIR [--jmf menu_font.jmf]   desk render of every screen to OUTDIR/*.png with PLACEHOLDER art (never the game's)
//   online_menu_test --render OUTDIR --disc DISC [--jmf ...]  the same with the GAME'S art, read from the player's own disc copy DISC through the
//     port's loaders (jponl::load_online_art and jpart::load_art over jpart::DirIo on DISC/PS3_GAME/USRDIR/data/PS3), decoded in memory only.
//     Only composited screenshots are written, and only into a folder that holds a README.txt starting PRIVATE and sits in no git work
//     tree (the private review folder); anything else is refused before the disc is read.
#include "../port/jsp/jsp_online_menu_paint.h"
#include "../port/jsp/jsp_online_menu_gate.h"

#include <cstdio>
#include <cstring>
#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <psapi.h>
#  undef near   // windows.h: the old near / far pointer words (this file has a near())
#  undef far
#endif
#include <map>
#include <string>
#include <vector>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define CHECKF(c, ...) do { if (!(c)) { std::printf("FAIL line %d: %s: ", __LINE__, #c); std::printf(__VA_ARGS__); std::printf("\n"); fails++; } } while (0)
using namespace jomb;
static bool near(float a, float b, float t) { return std::fabs(a - b) <= t; }

// ---- a synthetic heavy font (.jmf): every glyph a solid box with a 2 px rim plane; g j p q y descend ---------------------------------
static jpui::Jmf synth_jmf()
{
    const int first = 32, count = 95, cw = 22, ch = 48, base = 36, cap = 26, nst = 6, aw = count * cw, ah = nst * ch;
    std::vector<uint8_t> b;
    auto u32 = [&](uint32_t v) { for (int i = 0; i < 4; i++) b.push_back(uint8_t(v >> (8 * i))); };
    auto u16 = [&](uint32_t v) { b.push_back(uint8_t(v)); b.push_back(uint8_t(v >> 8)); };
    b.insert(b.end(), { 'J', 'M', 'F', '1' });
    u32(aw); u32(ah); u32(nst); u32(first); u32(count); u32(ch); u32(base); u32(ch); u32(cap);
    for (int g = 0; g < count; g++) { u16(g * cw); u16(0); u16(g == 0 ? 0 : cw); u16(0); u16(18 * 16); u16(0); u16(0); u16(0); }
    std::vector<uint8_t> at(size_t(aw) * ah * 4, 0);
    for (int g = 1; g < count; g++) {
        const char c = char(first + g);
        const bool desc = std::strchr("gjpqy", c) != nullptr, low = c >= 'a' && c <= 'z' && !std::strchr("bdfhklt", c);
        const int top = base - (low ? 19 : cap), bot = base + (desc ? 8 : 0);
        for (int pl = 0; pl < nst; pl++) {
            const int grow = pl == 2 ? 2 : 0;
            if (pl != 2 && pl != 3 && pl != 0) continue;
            for (int y = top - grow; y < bot + grow; y++)
                for (int x = 3 - grow; x < 17 + grow; x++) {
                    if (x < 0 || x >= cw || y < 0 || y >= ch) continue;
                    uint8_t* p = &at[(size_t(pl * ch + y) * aw + size_t(g * cw + x)) * 4];
                    p[0] = p[1] = p[2] = 255; p[3] = 255;
                }
        }
    }
    b.insert(b.end(), at.begin(), at.end());
    jpui::Jmf f; std::string why;
    if (!jpui::jmf_parse(b, f, &why)) std::printf("synthetic jmf refused: %s\n", why.c_str());
    return f;
}
// a brush plate 530 x 92: solid (alpha 255) exactly on the core x 48..462, y 24..58, a ragged fringe below alpha 200 round it
static jpart::Image synth_plate(bool gold)
{
    jpart::Image im; im.w = kSrcW; im.h = kSrcH; im.px.assign(size_t(im.w) * im.h * 4, 0);
    for (int y = 0; y < im.h; y++)
        for (int x = 0; x < im.w; x++) {
            uint8_t* p = &im.px[(size_t(y) * im.w + x) * 4];
            const bool core = x >= kSrcL && x < kSrcW - kSrcR && y >= kSrcT && y < kSrcH - kSrcB;
            const int dx = x < kSrcL ? kSrcL - x : x >= kSrcW - kSrcR ? x - (kSrcW - kSrcR) + 1 : 0, dy = y < kSrcT ? kSrcT - y : y >= kSrcH - kSrcB ? y - (kSrcH - kSrcB) + 1 : 0;
            const int a = core ? 255 : std::max(0, 190 - 4 * (dx + dy) - ((x * 7 + y * 13) % 23) * 3);
            p[0] = gold ? 246 : 18; p[1] = gold ? 196 : 18; p[2] = gold ? 40 : 22; p[3] = uint8_t(a);
        }
    return im;
}
// placeholder online art: the two tab plates and grey hero panels (no game data)
static jponl::OnlineArt placeholder_art()
{
    jponl::OnlineArt a;
    a.im[jponl::TAB_0] = synth_plate(false); a.im[jponl::TAB_2] = synth_plate(true);
    for (int h : { jponl::HERO_1, jponl::HERO_2, jponl::HERO_ONLINE, jponl::HERO_5, jponl::HERO_7, jponl::HERO_8 }) {
        jpart::Image& im = a.im[h]; im.w = 256; im.h = 256; im.px.resize(size_t(256) * 256 * 4);
        for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) {
            uint8_t* p = &im.px[(size_t(y) * 256 + x) * 4];
            const int v = 90 + ((x + y + h * 17) / 24 % 2) * 60 + y / 4;
            p[0] = uint8_t(std::min(255, v)); p[1] = uint8_t(std::min(255, v - 10 + h)); p[2] = uint8_t(std::min(255, v + 20)); p[3] = 255;
        }
    }
    return a;
}

// ---- fakes of the settings page's OS side -------------------------------------------------------------------------------------------
struct FakeBackend : jpm::Backend {
    int m = 1, preset = 0, saves = 0, begins = 0;
    std::string server = "repsn.example.net", name = "jstarsfan";
    bool begin(std::string& note) override { begins++; note = "Online settings read."; return true; }
    std::string row_text(int f) override { return f == 0 ? std::string("Method: ") + (m == 0 ? "off" : m == 1 ? "re-psn" : "community") : f == 1 ? "Server: " + server : f == 2 ? "Online name: " + name : "Preset: " + std::to_string(preset); }
    std::string get_text(int f) override { return f == 1 ? server : name; }
    std::string set_text(int f, const std::string& v) override { (f == 1 ? server : name) = v; return ""; }
    void cycle(int f, int d) override { if (f == 3) preset = (preset + d + 3) % 3; else m = (m + d + 3) % 3; }
    bool save(std::string& msg) override { saves++; msg = "Online settings saved."; return true; }
    const char* charset(int) override { return "abcdefghijklmnopqrstuvwxyz0123456789.-_:"; }
    size_t max_len(int f) override { return f == 1 ? 260 : 16; }
    int method() override { return m; }
    void set_method(int v) override { m = v; }
    std::string check() override { return ""; }
};
struct FakeIO : jpm::SettingsIO {
    std::string text; int saves = 0; std::map<std::string, std::string> env;
    bool load(std::string& t, std::string&) override { t = text; return true; }
    bool save(const std::string& t, std::string&) override { text = t; saves++; return true; }
    const char* active(const char* k) override { auto it = env.find(k); return it == env.end() ? nullptr : it->second.c_str(); }
    std::vector<std::string> lives;   // live(key, value) calls, "KEY=value"
    void live(const char* k, const char* v) override { lives.push_back(std::string(k) + "=" + v); }
    int poll_vk(bool) override { return 0; }
    std::string path() override { return "C:/Games/JSP/play_settings.txt"; }
};

// ---- room data ----------------------------------------------------------------------------------------------------------------------
static const uint32_t kBuild = 0x1234ABCDu;
static std::string attr_bin(uint16_t id, const std::string& v)
{
    std::string s; s += char(id >> 8); s += char(id & 0xFF); s += char(1); s += char(v.size() >> 8); s += char(v.size() & 0xFF); s += v; return s;
}
static jor::WireRoom wroom(uint64_t id, const std::string& host, int cur, int max, const char* mode, const char* name, uint32_t build = kBuild)
{
    jor::WireRoom w; w.id = id; w.owner = host; w.cur = cur; w.max = max;
    if (mode) {
        jor::Advert a; a.build = build; a.mode = jor::mode_from_key(mode); a.rollback = true; a.host = host; a.name = name ? name : "";
        w.external = attr_bin(0x0050, "x") + attr_bin(jor::kAdvertAttr, jor::make_advert(a));
    }
    return w;
}
static jor::RoomList rooms_r3(uint64_t at = 1000)
{
    jor::Context c; c.own_build = kBuild; c.max_players_setting = 4;
    jor::RoomList L(c);
    jor::WirePage p; p.total = 6;
    p.rooms = { wroom(6, "Hokage", 3, 4, "2v2", "Hokage Dojo"), wroom(5, "nathost", 1, 2, "1v1", "nathost's room"), wroom(4, "Kurosaki_88", 2, 4, "2v2", "Late night scraps"),
                wroom(3, "SaiyanSoul", 2, 4, "2v2", "Friends only"), wroom(2, "Deku_EU", 3, 4, "2v2", "EU evening lobby"), wroom(1, "gintoki_fan", 1, 2, "1v1", "Training partners") };
    L.requested(at); L.apply(p, 0, at);
    return L;
}
static Snap snap_with(const jor::RoomList& L, uint64_t now)
{
    Snap s; s.list = L; s.now = now; s.rtt = 61; s.server = "repsn.example.net"; s.version = "J-Stars Victory VS-EX  test14"; return s;
}

// ---- layout -------------------------------------------------------------------------------------------------------------------------
static void test_layout()
{
    CHECK(kFL == std::round(kSrcL * kFX) && kFR == std::round(kSrcR * kFX) && kFT == std::round(kSrcT * kFY) && kFB == std::round(kSrcB * kFY));
    CHECK(kFL == 36 && kFR == 51 && kFT == 10 && kFB == 14);
    // r3.py's measured plate widths (DESIGN-R3 section 2) give these ink widths back through tab_w, and its row ends (1286 / 1318 / 1432)
    const std::vector<float> hub = { 244 - 159.f, 289 - 159.f, 277 - 159.f, 316 - 159.f }, rooms = { 341 - 159.f, 268 - 159.f, 276 - 159.f, 273 - 159.f },
                             set = { 371 - 159.f, 319 - 159.f, 306 - 159.f, 276 - 159.f };
    CHECK(tab_w(hub[0]) == 244 && tab_w(set[0]) == 371);
    const TabRow h = tab_row(hub, 372), r = tab_row(rooms, 332), s = tab_row(set, 276);
    CHECKF(h.row_end == 1286 && r.row_end == 1318 && s.row_end == 1432, "row ends %.0f %.0f %.0f", h.row_end, r.row_end, s.row_end);
    CHECKF(h.status_x == 1452 && r.status_x == 1492 && s.status_x == 1548, "status x %.0f %.0f %.0f", h.status_x, r.status_x, s.status_x);
    CHECK(s.gap() == 116);   // "Saved when you leave" keeps a 116 px gap (spec)
    CHECK(h.glyph_l_x == kM && h.glyph_y == kTabY + 12 && h.x[0] == kM + kGlyph + 8 && h.x[1] == h.x[0] + h.w[0] - 8);
    // cores 79 px apart: the fringes overlap by 8 (51 + 36 - 8)
    CHECK(core_l(h.x[1]) - core_r(h.x[0], h.w[0]) == 79);
    CHECK(near(core_cy(), 250, 0.01f) && near(h.notch_cx(0), h.x[0] + kFL + (h.w[0] - kFL - kFR) / 2, 0.01f));
    // tiles: 568 x 216, 24 px gutters both ways, the lower row 28 px left of the upper (int(0.12 * 240))
    const Para t0 = tile(0), t1 = tile(1), t2 = tile(2), t3 = tile(3);
    CHECK(t0.x == kM + 28 && t0.y == kTop && t1.x - (t0.x + kTileW) == kGap && t2.y - (t0.y + kTileH) == kGap && t2.x == kM && t3.x == kM + kTileW + kGap);
    // the right tile column ends before the Recent plate (no overlap along the slant: the plates' edges at their own rows)
    CHECK(right_x(t1, t1.y) < edge_x(recent_plate(), t1.y) && right_x(t3, t3.y + t3.h) < edge_x(recent_plate(), t3.y + t3.h));
    CHECK(right_x(t0, t0.y) < edge_x(hub_rooms_plate(), t0.y) && right_x(t2, t2.y) < edge_x(hub_rooms_plate(), t2.y));   // the Rooms tab's two tiles
    // every plate inside the content box and above the help band; the grid's multiples of 8
    for (const Para& p : { recent_plate(), hub_rooms_plate(), rooms_list_plate(), rooms_detail_plate(), settings_plate(), settings_detail() })
        CHECK(p.x >= kM && p.x + p.w <= kW - kM && p.y == kTop && p.y + p.h == kBot && kBot < kBandY && int(p.x) % 8 == 0);
    CHECK(int(kTop) % 8 == 0 && int(kBot) % 8 == 0 && int(kBandY) % 8 == 0 && int(kLegY) % 8 == 0 && int(kSetPitch) % 8 == 0);
    // rows that fit: the settings rows' last visible baseline, the rooms page's six rows, the hub Rooms tab's four
    CHECK(kSetY0 + (kSetRows - 1) * kSetPitch + 16 < kBot);
    CHECK(kPageY0 + (kPageRows - 1) * kRoomPitch + 16 < kBot && kHubRoomsY0 + (kHubRoomRows - 1) * kRoomPitch + 16 < kBot - 32);
    // the ping column (bars 46 + "~180" + "ms") ends inside its plate at the last row
    CHECK(text_x(rooms_list_plate(), kPageY0 + 5 * kRoomPitch) + kPageCols.ping + 56 + 70 + 30 < right_x(rooms_list_plate(), kPageY0 + 5 * kRoomPitch));
    CHECK(text_x(hub_rooms_plate(), kHubRoomsY0 + 3 * kRoomPitch) + kHubCols.ping + 56 + 70 + 30 < right_x(hub_rooms_plate(), kHubRoomsY0 + 3 * kRoomPitch));
    // frames: 1080p, 720p, ultrawide (the 16:9 box centred, the same design gaps), 4:3 (centred vertically)
    const Frame f1 = frame_for(1920, 1080), f7 = frame_for(1280, 720), fw = frame_for(2560, 1080), f4 = frame_for(1024, 768);
    CHECK(f1.s == 1 && f1.ox == 0 && f7.s == 1280.0f / 1920 && fw.s == 1 && fw.ox == 320 && fw.wide() && !f1.wide());
    CHECK(near(f4.s, 1024.0f / 1920, 1e-5f) && near(f4.ox, 0, 1e-3f) && near(f4.oy, (768 - 1080 * f4.s) / 2, 1e-3f));
    CHECK(fw.X(s.row_end) < fw.X(s.status_x) && fw.X(kW - kM) == 2560 - 320 - 40);
    CHECK(scroll_top(0, 7, 10, 6) == 2 && scroll_top(2, 1, 10, 6) == 1 && scroll_top(0, 3, 4, 6) == 0);
}

// ---- tab margins, measured as r3.py measure does ---------------------------------------------------------------------------------------
struct Margins { float l = 1e9f, r = 1e9f, t = 1e9f, b = 1e9f; };
static Margins measure(const Mask& plate, const Mask& label)
{
    Margins m;
    auto solid = [&](int x, int y) { return plate.at(x, y) >= 200 / 255.0f; };
    auto inkp = [&](int x, int y) { return label.at(x, y) > 40 / 255.0f; };
    for (int y = label.y; y < label.y + label.h; y++) {
        int lo = -1, hi = -1;
        for (int x = label.x; x < label.x + label.w; x++) if (inkp(x, y)) { if (lo < 0) lo = x; hi = x; }
        if (lo < 0) continue;
        int rl = lo, rr = hi;
        while (solid(rl - 1, y)) rl--;
        while (solid(rr + 1, y)) rr++;
        m.l = std::min(m.l, float(lo - rl)); m.r = std::min(m.r, float(rr - hi));
    }
    for (int x = label.x; x < label.x + label.w; x++) {
        int lo = -1, hi = -1;
        for (int y = label.y; y < label.y + label.h; y++) if (inkp(x, y)) { if (lo < 0) lo = y; hi = y; }
        if (lo < 0) continue;
        int t = lo, b = hi;
        while (solid(x, t - 1)) t--;
        while (solid(x, b + 1)) b++;
        m.t = std::min(m.t, float(lo - t)); m.b = std::min(m.b, float(b - hi));
    }
    return m;
}
static void margins_at(const jpui::Jmf& font, const jponl::OnlineArt& art, int W, int H, const char* tag, bool print)
{
    const std::vector<std::vector<std::string>> rows = { { "Play", "Rooms", "Watch", "Settings" }, { "All rooms", "1 vs 1", "2 vs 2", "3 vs 3" },
                                                         { "Connection", "Netcode", "Discord", "About" } };
    for (const auto& names : rows) {
        Canvas c; c.make(W, H);
        PaintCache pc; Res res; res.online = &art; res.jmf = &font;
        Painter P(c, res, pc);
        const float ts = P.tab_label_size();
        std::vector<float> iw;
        for (const std::string& n : names) iw.push_back(P.ink(n, ts).second);
        const TabRow g = tab_row(iw, 300);
        const float base = P.tab_base();
        for (size_t i = 0; i < names.size(); i++) {
            for (int st : { TAB_ACTIVE, TAB_INACTIVE }) {
                const Mask pm = P.tab_plate(g.x[i], g.w[i], st);
                const std::pair<float, float> in = P.ink(names[i], ts);
                const float lx = ink_left(g.x[i]) - in.first;
                const Mask lm = jpui::jmf_mask(font, P.frame().X(lx), P.frame().Y(base), names[i], P.hscale(ts), 3);
                const Margins m = measure(pm, lm);
                const float s = P.frame().s;
                if (print && st == TAB_ACTIVE) std::printf("  %-6s %-10s size %4.1f plate %4.0f  margins left %3.0f right %3.0f top %3.0f bottom %3.0f\n", tag, names[i].c_str(), ts, g.w[i], m.l / s, m.r / s, m.t / s, m.b / s);
                CHECKF(m.l >= 32 * s - 1 && m.r >= 32 * s - 1, "%s %s: left %.1f right %.1f (scale %.2f)", tag, names[i].c_str(), m.l, m.r, s);
                CHECKF(m.t >= 14 * s - 1 && m.b >= 14 * s - 1, "%s %s: top %.1f bottom %.1f (scale %.2f)", tag, names[i].c_str(), m.t, m.b, s);
                CHECK(m.l < 1e8f && m.t < 1e8f);   // the label was drawn on solid ink at all
            }
        }
        CHECKF(g.row_end + 32 <= g.status_x, "%s: row end %.0f, status %.0f", tag, g.row_end, g.status_x);
    }
}
static void test_margins(const jpui::Jmf* real)
{
    const jpui::Jmf font = synth_jmf();
    CHECK(font.ok() && font.planes());
    const jponl::OnlineArt art = placeholder_art();
    { Canvas c; c.make(64, 64); PaintCache pc; Res r; r.jmf = &font; Painter P(c, r, pc); CHECK(P.tab_label_size() == kTabLabel); }   // a font that fits keeps 34
    margins_at(font, art, 1920, 1080, "1080p", false);
    margins_at(font, art, 1280, 720, "720p", false);
    margins_at(font, art, 2560, 1080, "21:9", false);
    if (real && real->ok()) { std::printf("tab margins with the real menu font (design px):\n"); margins_at(*real, art, 1920, 1080, "real", true); }
}

// ---- the flow -----------------------------------------------------------------------------------------------------------------------
static void press(Flow& f, uint16_t b, uint64_t& now) { f.feed(b, now); now += 50; f.feed(0, now); now += 50; f.update([&] { Snap s = f.snap; s.now = now; return s; }()); }
static std::vector<Action> acts(Flow& f) { return f.take(); }
static bool has(const std::vector<Action>& a, Go g, uint64_t room = 0) { for (const Action& x : a) if (x.go == g && (!room || x.room == room)) return true; return false; }

static void test_flow_hub()
{
    uint64_t now = 10000;
    Flow f; f.code_on = true; FakeBackend be; FakeIO io; f.be = &be; f.io = &io;
    f.update(snap_with(rooms_r3(), now));
    // a page that is not open ignores everything (the switch-off identity of the glue is checked in test_gate: nothing installs, and the
    // filter's closed path passes every report unchanged until a page was open)
    f.feed(B_CROSS, now); f.feed(0, now); f.update(f.snap);
    CHECK(!f.open && f.take().empty());
    f.open_hub(now);
    CHECK(f.open && f.screen == S_HUB && f.hub_tab == HT_PLAY && f.zone == Z_MAIN && f.tile == T_QUICK);
    f.feed(B_CROSS, now);   // the Cross still held from Online Battle: no press
    CHECK(f.dlg == D_NONE && f.take().empty());
    f.feed(0, now);
    // the 2x2 grid
    press(f, B_RIGHT, now); CHECK(f.tile == 1);
    press(f, B_RIGHT, now); CHECK(f.tile == 1 && f.zone == Z_MAIN);   // Recent off: Right stays
    press(f, B_DOWN, now); CHECK(f.tile == 3);
    press(f, B_LEFT, now); CHECK(f.tile == 2);
    press(f, B_UP, now); CHECK(f.tile == 0);
    press(f, B_UP, now); CHECK(f.zone == Z_TABS && f.tab_focus == HT_PLAY);
    press(f, B_RIGHT, now); CHECK(f.tab_focus == HT_ROOMS);
    press(f, B_RIGHT, now); CHECK(f.tab_focus == HT_SETTINGS);   // Watch is skipped
    { const PageView v = f.view(1920, 1080); CHECK(v.tabs[2].state == TAB_DISABLED && v.tabs[3].state == TAB_FOCUSED && v.tabs[0].state == TAB_ACTIVE && v.tile_focus == -1); }
    press(f, B_DOWN, now); CHECK(f.zone == Z_MAIN);
    // L1 / R1: Play -> Rooms -> (Watch skipped) -> Settings opens the settings page; Circle there saves and comes back to Rooms
    press(f, B_R1, now); CHECK(f.hub_tab == HT_ROOMS && f.zone == Z_MAIN && f.room_sel == 0);
    press(f, B_R1, now); CHECK(f.screen == S_SETTINGS && f.set.tab == ST_CONNECTION);
    press(f, B_CIRCLE, now); CHECK(f.screen == S_HUB && f.hub_tab == HT_ROOMS);
    press(f, B_L1, now); CHECK(f.hub_tab == HT_PLAY);
    press(f, B_L1, now); CHECK(f.screen == S_SETTINGS);   // wraps from Play to Settings
    press(f, B_CIRCLE, now); CHECK(f.screen == S_HUB && f.hub_tab == HT_PLAY);
    f.take();
    // Ranked hands off to the game's own Rank Match
    press(f, B_RIGHT, now); press(f, B_CROSS, now);
    { const auto a = acts(f); CHECK(has(a, Go::Ranked) && a.size() == 1); }
    // Quick Play: a tagged room of this build with the most players: the 2 vs 2 "Hokage Dojo" (3 of 4), joined at once
    press(f, B_LEFT, now); press(f, B_CROSS, now);
    { const auto a = acts(f); CHECK(has(a, Go::Refresh) && has(a, Go::JoinRoom, 6) && f.dlg == D_NONE && f.last_joined == 6); }
    // Direct Connection: the Netcode tab of Online Settings (the existing direct-IP keys)
    press(f, B_DOWN, now); press(f, B_RIGHT, now); CHECK(f.tile == T_DIRECT);
    press(f, B_CROSS, now); CHECK(f.screen == S_SETTINGS && f.set.tab == ST_NETCODE && f.take().empty());
    press(f, B_CIRCLE, now); CHECK(f.screen == S_HUB && f.tile == T_DIRECT);
    // Triangle: the Discord hint; Circle leaves Online Battle
    press(f, B_TRIANGLE, now); CHECK(!f.msg.empty() && f.take().empty());
    press(f, B_CIRCLE, now); CHECK(has(acts(f), Go::Leave));
    // Recent opponents: only with JSP_ONLINE_RECENT=1 and entries; Right from the right column goes in, Square / Cross create a room for them
    Snap s = f.snap; s.recent_on = true; s.recent = { { "Kurosaki_88", "1 vs 1", "2 min ago" }, { "nathost", "2 vs 2", "today" } };
    f.update(s);
    press(f, B_UP, now); press(f, B_RIGHT, now); CHECK(f.tile == T_RANKED);
    press(f, B_RIGHT, now); CHECK(f.zone == Z_SIDE && f.recent_sel == 0);
    press(f, B_DOWN, now); press(f, B_DOWN, now); CHECK(f.recent_sel == 1);
    { const PageView v = f.view(1920, 1080); CHECK(v.recent_on && v.recent.size() == 2 && v.recent_focus == 1 && v.tile_focus == -1); }
    press(f, B_SQUARE, now);
    {   // FIX (test15 review 9): the "tell NAME" hint rides on the hand-off, so the notice that replaces the page's message shows it
        const auto a = acts(f); CHECK(a.size() == 1 && a[0].go == Go::Create && a[0].hint == "Tell nathost to pick your room in Rooms.");
        const std::string n = handoff_notice(a[0]); CHECK(n == "Tell nathost to pick your room in Rooms. Circle stops it." && n.size() <= 70);
        Action plain; plain.go = Go::Create; CHECK(handoff_notice(plain).find("Opening Friendly Match") == 0);
        CHECK(kHintNoticeMs > 1200 && std::string(kDriveStripStop) == "Circle: Stop");
    }
    press(f, B_LEFT, now); CHECK(f.zone == Z_MAIN && f.tile == T_RANKED);
    // idle: 180 s without input leaves; 0 = never
    f.take(); f.last_input = now;
    Snap s2 = f.snap; s2.now = now + kIdleLeaveMs - 1; f.update(s2); CHECK(f.take().empty());
    s2.now = now + kIdleLeaveMs; f.update(s2); CHECK(has(acts(f), Go::Leave));
    f.idle_ms = 0; s2.now = now + 10 * kIdleLeaveMs; f.update(s2); CHECK(f.take().empty());
}

static void test_flow_quick()
{
    uint64_t now = 50000;
    Flow f; f.code_on = true;
    // no data yet: Finding a room; then the server's error: Can't reach re-psn; Try again; Online Settings
    jor::RoomList L; L.requested(now);
    f.update(snap_with(L, now)); f.open_hub(now); f.feed(0, now);
    press(f, B_CROSS, now);
    CHECK(f.dlg == D_LOADING && has(acts(f), Go::Refresh));
    { const PageView v = f.view(1920, 1080); CHECK(v.dlg.kind == D_LOADING && v.dlg.buttons.size() == 1 && v.dlg.timer == "0:00"); }
    L.failed("no answer from the server");
    Snap s = f.snap; s.list = L; s.now = now; f.update(s);
    CHECK(f.dlg == D_LOADING);
    s.now = now + kQuickErrorMs; f.update(s); now = s.now;
    CHECK(f.dlg == D_ERROR && f.dlg_btn == 0);
    { const PageView v = f.view(1920, 1080); CHECK(v.dlg.buttons.size() == 2 && v.dlg.buttons[0] == "Try Again" && v.dlg.line1.find("No answer") != std::string::npos); }
    press(f, B_CROSS, now); CHECK(f.dlg == D_LOADING);   // Try again (the default): the old error is not believed before the new request
    s.list = L; s.now = now; f.update(s); CHECK(f.dlg == D_LOADING);
    s.now = now + kQuickErrorMs; f.update(s); CHECK(f.dlg == D_ERROR);
    press(f, B_RIGHT, now); press(f, B_CROSS, now); CHECK(f.dlg == D_NONE && f.screen == S_SETTINGS && f.set.tab == ST_CONNECTION);
    press(f, B_CIRCLE, now); CHECK(f.screen == S_HUB);
    // FIX (test14): open rooms but none tagged for this build (the tag is off by default): the game's own Search for a Room after kQuickFallbackMs
    jor::Context c; c.own_build = kBuild; jor::RoomList L2(c); jor::WirePage p; p.total = 2;
    p.rooms = { wroom(9, "oldbuild", 1, 4, "2v2", "x", 0x11111111u), wroom(8, "untagged", 1, 4, nullptr, nullptr) };
    L2.requested(now); L2.apply(p, 0, now);
    s.list = L2; s.now = now; f.update(s); f.take();
    press(f, B_CROSS, now); CHECK(f.dlg == D_LOADING); f.take();
    s.now = f.dlg_since + kQuickFallbackMs - 1; f.update(s); CHECK(f.dlg == D_LOADING && f.take().empty());
    s.now = f.dlg_since + kQuickFallbackMs; f.update(s);
    { const auto a = acts(f); CHECK(has(a, Go::Search) && !has(a, Go::JoinRoom) && f.dlg == D_NONE); }
    // a list with no open room at all: wait 30 s, then No open room: Create a Room (default) / Search again; Circle closes back on the tile
    jor::RoomList L0(c); jor::WirePage p0; p0.total = 0; L0.requested(now); L0.apply(p0, 0, now);
    s.list = L0; s.now = now; f.update(s); f.take();
    press(f, B_CROSS, now); CHECK(f.dlg == D_LOADING);
    s.now = f.dlg_since + kQuickFallbackMs + 100; f.update(s); CHECK(f.dlg == D_LOADING);
    s.now = now + kQuickWaitMs - 200; f.update(s); CHECK(f.dlg == D_LOADING);
    { const PageView v = f.view(1920, 1080); CHECK(v.dlg.timer == "0:29"); }
    s.now = now + kQuickWaitMs + 100; f.update(s); CHECK(f.dlg == D_NOROOM);
    f.feed(B_CROSS, s.now); f.feed(0, s.now);
    CHECK(has(acts(f), Go::Create) && f.dlg == D_NONE);
    press(f, B_CROSS, now); f.take(); f.feed(B_CIRCLE, now); f.feed(0, now); CHECK(f.dlg == D_NONE && f.tile == T_QUICK && f.take().empty());   // Cancel
    // the port's room list off: the game's own Search for a Room
    s.list_on = false; s.now = now; f.update(s);
    press(f, B_CROSS, now); { const auto a = acts(f); CHECK(has(a, Go::Search) && f.dlg == D_NONE); }
    // the decision alone
    jor::RoomEntry pick;
    Snap q = snap_with(rooms_r3(), 0); CHECK(quick_play(q, 0, 100, &pick) == QP::Join && pick.id == 6);
    q.list_on = false; CHECK(quick_play(q, 0, 100, &pick) == QP::GameSearch);
    {   // FIX (test14): untagged rooms only: wait, then the game's own search (never a blind join); an error before any data stays an error
        jor::Context c2; c2.own_build = kBuild; jor::RoomList U(c2); jor::WirePage w; w.total = 1; w.rooms = { wroom(30, "YuujiDev", 1, 4, nullptr, nullptr) };
        U.requested(0); U.apply(w, 0, 0);
        Snap u = snap_with(U, 0);
        CHECK(quick_play(u, 0, kQuickFallbackMs - 1, &pick) == QP::Wait);
        CHECK(quick_play(u, 0, kQuickFallbackMs, &pick) == QP::GameSearch);
        CHECK(quick_play(u, 0, kQuickWaitMs + 1, &pick) == QP::GameSearch);
        jor::RoomList E(c2); E.requested(0); E.failed("no answer from the server");
        CHECK(quick_play(snap_with(E, 0), 0, kQuickFallbackMs, &pick) == QP::Error);
    }
    {   // FIX (test15 review 5): only full rooms listed (the list already drops cur >= max; a tagged 1 vs 1 room with 2 still shows 4 places):
        // no hand-off to the game's search (it finds nothing); wait, then No open room
        jor::Context c3; c3.own_build = kBuild; jor::RoomList F(c3); jor::WirePage w; w.total = 3;
        w.rooms = { wroom(40, "Duo", 2, 4, "1v1", "x", 0x11111111u), wroom(41, "Duo2", 2, 4, "1v1", "y", 0x11111111u), wroom(43, "Full4", 4, 4, nullptr, nullptr) };
        F.requested(0); F.apply(w, 0, 0);
        Snap fs = snap_with(F, 0);
        CHECK(!fs.list.rooms(jor::Tab::All).empty() && !has_open_room(fs.list.rooms(jor::Tab::All)));
        CHECK(quick_play(fs, 0, kQuickFallbackMs, &pick) == QP::Wait && quick_play(fs, 0, kQuickWaitMs, &pick) == QP::NoRoom);
        // one free place among them: the game's search after kQuickFallbackMs, as before
        w.rooms.push_back(wroom(42, "Open", 3, 4, nullptr, nullptr)); w.total = 4;
        jor::RoomList G(c3); G.requested(0); G.apply(w, 0, 0);
        CHECK(quick_play(snap_with(G, 0), 0, kQuickFallbackMs, &pick) == QP::GameSearch);
        // the rule: members < max; a tagged 1 vs 1 room is full with 2 even when the game's room shows 4 places
        jor::RoomEntry e; e.members = 2; e.max = 4; CHECK(room_open(e));
        e.mode = jor::Mode::M1v1; CHECK(!room_open(e));
        e.members = 1; CHECK(room_open(e));
        e.mode = jor::Mode::Unknown; e.members = 4; CHECK(!room_open(e));
        // FIX (test15 review 5, open item): with 3-4 player rollback on, a tagged 1 vs 1 room of this build with 2 reads Rollback; Quick Play
        // still never joins it (quick_pick uses the same rule), and with only such rooms it waits, then No open room
        jor::Context c4 = c3; c4.max_players_setting = 4; jor::RoomList H(c4); jor::WirePage w4; w4.total = 1;
        w4.rooms = { wroom(44, "Duo", 2, 4, "1v1", "x") };
        H.requested(0); H.apply(w4, 0, 0);
        Snap hs = snap_with(H, 0);
        CHECK(hs.list.rooms(jor::Tab::All).size() == 1 && hs.list.rooms(jor::Tab::All)[0].rollback);
        for (uint64_t t : { (uint64_t)0, kQuickFallbackMs, kQuickWaitMs - 1 }) CHECK(quick_play(hs, 0, t, &pick) == QP::Wait);
        CHECK(quick_play(hs, 0, kQuickWaitMs, &pick) == QP::NoRoom);
        w4.rooms.push_back(wroom(45, "Solo", 1, 4, "1v1", "y")); w4.total = 2;
        jor::RoomList H2(c4); H2.requested(0); H2.apply(w4, 0, 0);
        CHECK(quick_play(snap_with(H2, 0), 0, 0, &pick) == QP::Join && pick.id == 45);
    }
    {   // FIX (text review): Join with Code greyed ("Coming later") by default; the hub's player text has no server jargon and no switch names
        uint64_t t0 = 70000; Flow h; h.update(snap_with(rooms_r3(t0), t0)); h.open_hub(t0); h.feed(0, t0);
        PageView v = h.view(1920, 1080);
        CHECK(v.tiles.size() == 4 && v.tiles[2].off && v.tiles[2].sub == "Coming later." && v.tiles[1].name == "Rank Match" && !v.tiles[0].off);
        for (const TileV& tv : v.tiles) CHECK(tv.sub.size() <= 22);
        CHECK(v.status.find("re-psn") == std::string::npos && v.status.find("rooms open") != std::string::npos && v.badge == "Rollback On");
        press(h, B_DOWN, t0); press(h, B_CROSS, t0); CHECK(h.screen == S_HUB && h.msg == "Room codes are coming later." && h.take().empty());
        press(h, B_R1, t0); v = h.view(1920, 1080);
        CHECK(v.tiles.size() == 2 && v.tiles[1].name == "All Rooms" && v.tiles[0].sub.size() <= 22 && v.tiles[1].sub.size() <= 22);
        for (const char* p : { "re-psn", "JSP_" }) CHECK(v.help.find(p) == std::string::npos && v.state_line1.find(p) == std::string::npos);
    }
    {   // ENHANCEMENT (test15, Rank Match on rollback): the Rank Match tile says ROLLBACK only when ranked rollback is on; off, the game's own netcode
        for (int on = 0; on < 2; on++) {
            uint64_t t0 = 71000; Snap sn = snap_with(rooms_r3(t0), t0); sn.ranked_rb = on != 0;
            Flow h; h.update(sn); h.open_hub(t0); h.feed(0, t0);
            h.zone = Z_MAIN; h.tile = T_RANKED;
            const PageView v = h.view(1920, 1080);
            const TileV& r = v.tiles[T_RANKED];
            CHECK(r.name == "Rank Match" && r.sub.size() <= 22 && v.help.size() <= 105);
            for (const std::string* s2 : { &r.sub, &v.help })
                for (const char* p : { "re-psn", "JSP_", "3 vs 3", "3v3" }) CHECK(s2->find(p) == std::string::npos);
            if (on) {
                CHECK(r.chips.size() == 1 && r.chips[0].text == "ROLLBACK" && r.sub == "Played on rollback.");
                CHECK(v.help == "Opens the game's Rank Match, played with rollback. Everyone in the match needs test15.");
                CHECK(v.help.find("netcode") == std::string::npos && r.sub.find("netcode") == std::string::npos);
            } else {
                CHECK(r.chips.empty() && r.sub == "The game's netcode.");
                CHECK(v.help == "Opens the game's Rank Match. It uses the game's own netcode, not rollback.");
            }
            CHECK(v.tiles[T_QUICK].chips.size() == 1 && v.tiles[T_QUICK].chips[0].text == "ROLLBACK");   // Quick Play unchanged
        }
    }
    {   // FIX (test15 release review L5): the Quick Play help says the game's room search (its fallback) gets rollback only on the same version
        uint64_t t0 = 72000; Flow h; h.update(snap_with(rooms_r3(t0), t0)); h.open_hub(t0); h.feed(0, t0);
        h.zone = Z_MAIN; h.tile = T_QUICK;
        const PageView v = h.view(1920, 1080);
        CHECK(v.help == kQuickHelpText && v.help.size() <= 105 && v.help.find("rollback needs the same version") != std::string::npos);
        CHECK(v.tiles[T_QUICK].chips.size() == 1 && v.tiles[T_QUICK].chips[0].text == "ROLLBACK");
        for (const char* p : { "re-psn", "JSP_" }) CHECK(v.help.find(p) == std::string::npos);
    }
    {   // FIX (test15 release review L6): Circle on the hand-off notice says when Create already saved the room mode
        CHECK(std::string(stopped_text(0)) == "Stopped. Nothing was opened.");
        CHECK(std::string(stopped_text(1)) == "Stopped. Room mode 1 VS 1 was saved; nothing was opened.");
        CHECK(std::string(stopped_text(2)) == "Stopped. Room mode 2 VS 2 was saved; nothing was opened.");
        for (int m = 0; m < 3; m++) CHECK(std::string(stopped_text(m)).size() <= 70);
    }
}

static void test_flow_rooms()
{
    uint64_t now = 90000;
    Flow f; f.code_on = true; f.update(snap_with(rooms_r3(), now)); f.open_hub(now); f.feed(0, now);
    press(f, B_R1, now); CHECK(f.hub_tab == HT_ROOMS && f.zone == Z_MAIN);
    { const PageView v = f.view(1920, 1080); CHECK(v.rooms.size() == 4 && v.room_sel == 0 && v.rooms[0].name == "Hokage Dojo" && v.rooms_foot == "2 more in All Rooms" && v.tiles.size() == 2); }
    press(f, B_DOWN, now); press(f, B_CROSS, now); CHECK(has(acts(f), Go::JoinRoom, 5));
    press(f, B_TRIANGLE, now); CHECK(has(acts(f), Go::Refresh));
    press(f, B_SQUARE, now); CHECK(has(acts(f), Go::Create));
    press(f, B_LEFT, now); CHECK(f.zone == Z_SIDE && f.side == 0);
    press(f, B_CROSS, now); CHECK(has(acts(f), Go::Create));
    press(f, B_DOWN, now); press(f, B_CROSS, now); CHECK(f.screen == S_ROOMS && f.filter == 0 && f.page_sel == 1);   // focus: the room last joined (5)
    f.take();
    // filters: All -> 1 vs 1 -> 2 vs 2 -> (3 vs 3 skipped) -> All; L1 from All -> 2 vs 2
    press(f, B_R1, now); CHECK(f.filter == 1 && f.page_rooms().size() == 2);
    press(f, B_R1, now); CHECK(f.filter == 2 && f.page_rooms().size() == 4);
    press(f, B_R1, now); CHECK(f.filter == 0);
    press(f, B_L1, now); CHECK(f.filter == 2);
    { const PageView v = f.view(1920, 1080); CHECK(v.tabs.size() == 4 && v.tabs[3].state == TAB_DISABLED && v.tabs[2].state == TAB_ACTIVE && v.has_detail && v.detail.rb == int(jor::Rb::Yes)); }
    // Up / Down wrap
    press(f, B_UP, now); CHECK(f.page_sel == 3);
    press(f, B_DOWN, now); CHECK(f.page_sel == 0);
    press(f, B_CROSS, now); CHECK(has(acts(f), Go::JoinRoom, 6));
    press(f, B_CIRCLE, now); CHECK(f.screen == S_HUB && f.hub_tab == HT_ROOMS);
    // the empty page: Create a Room by default, Search again below
    Flow e; jor::Context c; jor::RoomList L(c); jor::WirePage p; L.requested(now); L.apply(p, 0, now);
    e.update(snap_with(L, now)); e.open_hub(now); e.feed(0, now);
    press(e, B_R1, now); CHECK(e.zone == Z_SIDE && e.side == 0);   // no room: the Create tile has the focus
    press(e, B_DOWN, now); press(e, B_CROSS, now); CHECK(e.screen == S_ROOMS);
    { const PageView v = e.view(1920, 1080); CHECK(v.rooms.empty() && v.state_title == "No open rooms" && v.empty_focus == 0); }
    e.take();
    press(e, B_CROSS, now); CHECK(has(acts(e), Go::Create));
    press(e, B_DOWN, now); press(e, B_CROSS, now); CHECK(has(acts(e), Go::Refresh));
}

static void test_flow_code()
{
    uint64_t now = 120000;
    const std::string server = "repsn.example.net";
    Flow f; f.code_on = true; f.update(snap_with(rooms_r3(), now)); f.open_hub(now); f.feed(0, now);
    press(f, B_DOWN, now); press(f, B_CROSS, now); CHECK(f.screen == S_CODE && f.code.empty());
    const std::string code = jocode::encode(server, 4, "Kurosaki_88");
    CHECK(code.size() == 9);
    // type it with the d-pad: each symbol from the first letter by Down steps, Right to the next place
    for (size_t i = 0; i < code.size(); i++) {
        const int idx = int(std::strchr(jocode::kAlphabet, code[i]) - jocode::kAlphabet);
        press(f, B_DOWN, now);
        for (int k = 0; k < idx; k++) press(f, B_DOWN, now);
        if (i + 1 < code.size()) press(f, B_RIGHT, now);
    }
    CHECK(f.code == code);
    press(f, B_CROSS, now); CHECK(has(acts(f), Go::JoinRoom, 4));
    // a stale code: room 4 belongs to someone else now
    uint64_t room = 0; std::string why;
    CHECK(code_decision(jocode::encode(server, 4, "someone_else"), server, rooms_r3(), &room, &why) == Go::None && why.find("out of date") != std::string::npos);
    CHECK(code_decision("ABCD-EFGH", server, rooms_r3(), &room, &why) == Go::None && why.find("invite") != std::string::npos);
    CHECK(code_decision(code.substr(0, 8), server, rooms_r3(), &room, &why) == Go::None && !why.empty());
    press(f, B_SQUARE, now); CHECK(f.code.size() == 8);
    press(f, B_CIRCLE, now); CHECK(f.screen == S_HUB && f.tile == T_CODE);
}

// The new page against the old one: the same choices write the same file and call the backend's save the same way.
static void test_settings()
{
    uint64_t now = 200000;
    auto old_page = [](FakeBackend& be, FakeIO& io, int steps_right) {
        jpm::Menu m; m.be = &be; m.io = &io; m.enter_online();
        for (int i = 0; i < steps_right; i++) m.feed_online(jpm::BTN_RIGHT), m.feed_online(0);
        std::string msg; const bool ok = m.net_save(msg); (void)ok;
        return io.text;
    };
    for (int steps = 1; steps <= 3; steps++) {
        FakeBackend b1, b2; FakeIO i1, i2;
        i1.text = i2.text = "RES_SCALE=2\nJSP_ROLLBACK=0\n";
        const std::string want = old_page(b1, i1, steps);
        Flow f; f.code_on = true; f.be = &b2; f.io = &i2; f.update(snap_with(rooms_r3(), now)); f.open_hub(now); f.feed(0, now);
        press(f, B_L1, now); CHECK(f.screen == S_SETTINGS);
        press(f, B_R1, now); CHECK(f.set.tab == ST_NETCODE && f.set.row() == jpno::R_NETCODE);
        for (int i = 0; i < steps; i++) press(f, B_RIGHT, now);
        CHECK(f.set.edited() && i2.saves == 0);   // nothing written while the page is open
        press(f, B_CIRCLE, now);                  // saved when you leave
        CHECKF(i2.text == want, "steps %d: new page wrote\n%s\nold page wrote\n%s", steps, i2.text.c_str(), want.c_str());
        CHECK(b2.saves == b1.saves && f.screen == S_HUB);
    }
    // a working copy that cannot be saved: the page stays, the dialog offers Stay (default) or Leave without saving
    FakeBackend be; be.m = 0; FakeIO io; io.text = "JSP_ROLLBACK=1\nJSP_ROLLBACK_JOIN=1.2.3\n";
    Flow f; f.code_on = true; f.be = &be; f.io = &io; f.update(snap_with(rooms_r3(), now)); f.open_hub(now); f.feed(0, now);
    press(f, B_L1, now); press(f, B_R1, now);
    CHECKF(f.set.m.nc == jpno::NC_ROLLBACK && !f.set.m.rb.host, "nc %d host %d net_on %d saved %d msg %s", f.set.m.nc, int(f.set.m.rb.host), int(f.set.m.net_on), f.set.m.nc_saved, f.set.m.msg.c_str());
    { const std::vector<int> r = f.set.rows(ST_NETCODE); CHECK(r.size() == 9 && r[0] == jpno::R_NETCODE && r[3] == jpno::R_JOIN && r[4] == SR_MODE && r[5] == SR_PING && r[7] == SR_MENUAUTO && r[8] == SR_RESTORE); }
    press(f, B_DOWN, now); press(f, B_RIGHT, now);   // Connection: Direct IP -> re-psn ...
    press(f, B_LEFT, now);                           // ... and back: edited, the join address still bad
    press(f, B_CIRCLE, now);
    CHECK(f.dlg == D_UNSAVED && f.screen == S_SETTINGS && io.saves == 0);
    { const PageView v = f.view(1920, 1080); CHECK(v.dlg.buttons.size() == 2 && v.dlg.buttons[0] == "Stay" && v.dlg.line1.find("IP:port") != std::string::npos); }
    press(f, B_CROSS, now); CHECK(f.dlg == D_NONE && f.screen == S_SETTINGS && f.set.edited());   // Stay: the changes are kept
    press(f, B_CIRCLE, now); press(f, B_RIGHT, now); const int begins = be.begins; press(f, B_CROSS, now);
    CHECK(f.screen == S_HUB && io.saves == 0 && be.begins == begins + 1);   // Leave without saving: nothing written, the backend read again
    // the switches: Ping (default on), Badge (default off); Restore asks first (Cancel is the default)
    FakeBackend b3; b3.m = 0; FakeIO i3; i3.text = "JSP_ROLLBACK=1\n";
    Flow g; g.code_on = true; g.be = &b3; g.io = &i3; g.update(snap_with(rooms_r3(), now)); g.open_hub(now); g.feed(0, now);
    press(g, B_L1, now); press(g, B_R1, now);
    CHECK(g.set.m.nc == jpno::NC_ROLLBACK);
    {   // test15 tester request: "Auto menu presses after a match" (JSP_MENU_AUTO), default Off, exactly "1" = On, local key, Restore turns it Off
        const int mi = extra_index(SR_MENUAUTO);
        CHECK(mi >= 0 && std::string(extras()[mi].key) == "JSP_MENU_AUTO" && !extras()[mi].dflt);
        CHECK(!extra_on(mi, nullptr) && !extra_on(mi, "0") && !extra_on(mi, "") && !extra_on(mi, "yes") && !extra_on(mi, "10") && extra_on(mi, "1"));
        CHECK(std::string(extra_text(mi, true)) == "1" && std::string(extra_text(mi, false)) == "0");
    }
    while (g.set.row() != SR_BADGE) press(g, B_DOWN, now);
    press(g, B_RIGHT, now); CHECK(g.set.value(SR_BADGE) == "On");
    press(g, B_SQUARE, now); CHECK(g.dlg == D_RESTORE && g.dlg_btn == 1);
    press(g, B_CROSS, now); CHECK(g.dlg == D_NONE && g.set.value(SR_BADGE) == "On");   // Cancel
    press(g, B_CIRCLE, now);
    CHECK(i3.text.find("JSP_ROLLBACK_BADGE=1") != std::string::npos && i3.text.find("JSP_ROLLBACK_PING") == std::string::npos);
    press(g, B_L1, now); press(g, B_R1, now);
    press(g, B_SQUARE, now); press(g, B_LEFT, now); press(g, B_CROSS, now);   // Restore
    CHECK(g.set.value(SR_BADGE) == "Off" && g.set.value(SR_PING) == "On");
    press(g, B_CIRCLE, now);
    CHECK(i3.text.find("JSP_ROLLBACK_BADGE=0") != std::string::npos && i3.text.find("JSP_ROLLBACK_PING") == std::string::npos);
    // Discord tab: Recent opponents on writes exactly "1" (its reader takes only that)
    press(g, B_L1, now); press(g, B_R1, now); press(g, B_R1, now); CHECK(g.set.tab == ST_DISCORD);
    while (g.set.row() != SR_RECENT) press(g, B_DOWN, now);
    press(g, B_CROSS, now); press(g, B_CIRCLE, now);
    CHECK(i3.text.find("JSP_ONLINE_RECENT=1") != std::string::npos && extra_on(extra_index(SR_RECENT), "1") && !extra_on(extra_index(SR_RECENT), "yes"));
    // the picker on Online name: L1 / R1 inside it are the picker's (ten letters), not tabs; Circle cancels it
    press(g, B_L1, now); CHECK(g.screen == S_SETTINGS && g.set.tab == ST_CONNECTION);
    while (g.set.row() != jpm::ROW_NAME && g.set.sel < 5) press(g, B_DOWN, now);
    CHECK(g.set.row() == jpm::ROW_NAME);
    press(g, B_CROSS, now); CHECK(g.set.editing());
    press(g, B_R1, now); CHECK(g.set.editing() && g.set.tab == ST_CONNECTION);
    press(g, B_CIRCLE, now); CHECK(!g.set.editing() && g.screen == S_SETTINGS && b3.name == "jstarsfan");
    // Port Settings > Online with the switch on: the page alone; Circle saves and goes back to Port Settings
    Flow ps; ps.be = &b3; ps.io = &i3; ps.open_settings_only(now); ps.feed(0, now);
    CHECK(ps.open && ps.screen == S_SETTINGS && ps.from_port_menu);
    press(ps, B_CIRCLE, now); CHECK(has(acts(ps), Go::BackToPortMenu));
    // read only (no backend): no rows, no crash, Circle leaves
    Flow ro; ro.open_hub(now); ro.feed(0, now); press(ro, B_L1, now); CHECK(ro.screen == S_SETTINGS && ro.set.rows(ST_CONNECTION).empty());
    press(ro, B_DOWN, now); press(ro, B_CIRCLE, now); CHECK(ro.screen == S_HUB);
}

// ---- the glue's decisions (jsp_online_menu_gate.h) and the review fixes ---------------------------------------------------------------
// The glue (jsp_online_menu.cpp) as the pad thread runs it, with fakes for the game: the main list, the autopilot, the join target.
struct FakeGame {
    bool main_list = true, nav = false, shown = false;
    int join_state = 0; uint64_t join_room = 0; int join_dones = 0;
    std::vector<std::string> log;
};
struct GlueSim {
    Flow f; Gate g; FakeGame* game = nullptr; uint16_t prev = 0;
    uint16_t inject = 0;   // a hand-off script's press this frame (jsp_native_nav_pad), added after the player's own buttons
    // one report per port per frame, as the pad filter sees it; returns what the game and the filters after this one see
    uint16_t frame(uint32_t port, uint16_t raw, uint64_t now, uint16_t* lx_out = nullptr, uint16_t lx = 0x80, uint16_t ly = 0x80)
    {
        uint16_t b = raw;
        if (!f.open) {
            g.release(port, &b, &lx, &ly);
            if (port == 0) {
                const uint16_t own = b;
                b = uint16_t(b | inject);
                if (g.join_room() && g.join_tick(game->nav, game->join_state, game->join_room)) { game->join_dones++; game->join_state = 0; }
                const uint16_t edge = uint16_t(own & ~prev); prev = own;
                if ((edge & B_CROSS) && open_hub_now(true, game->main_list, true, kOnlineBattleRow, true, game->nav)) {
                    b = uint16_t(b & ~B_CROSS);
                    f.open_hub(now); g.opened(now, true, game->nav); game->shown = false;
                }
            }
            if (lx_out) *lx_out = lx;
            return b;
        }
        b = 0;
        if (port == 0) {
            const Gate::Open o = g.open_tick(now, game->shown, game->nav, game->main_list);
            if (o == Gate::CLOSE_DRIVE || o == Gate::CLOSE_LIST) { f.close(o == Gate::CLOSE_DRIVE ? "drive" : "list"); g.closed(); return 0; }
            if (o == Gate::FEED) f.feed(raw, now);
            Snap s = f.snap; s.now = now; f.update(s);
            for (const Action& a : f.take()) {
                if (a.go == Go::Leave) { f.close("leave"); g.closed(); }
                if (a.go == Go::JoinRoom) { g.join_set(a.room); game->join_room = a.room; game->join_state = 1; f.close("hand-off"); g.closed(); game->nav = true; g.join_driving(); }
            }
        }
        return b;
    }
};
// The host's room mode: the Create a Room chips (Left / Right, Cross creates) and the Netcode tab's Room mode row are one key,
// JSP_ONLINE_MODE ("1v1" / "2v2", lane K's jsp_net_1v1.h), written as the Settings page writes it and set live; JSP_ONLINE_1V1=0 greys 1 vs 1.
static int chip_kind(const PageView& v, const char* name)
{
    for (const auto& t : v.tiles) for (const auto& c : t.chips) if (c.text == name) return c.kind;
    return -1;
}
// FIX (test14 tester logs): the Discord row as the presence sees it (jdp::choose_app_id): with only the build's offered service it reads Off
// until the player turns it On, which writes JSP_DISCORD=1 (the opt-in jsp_discord.cpp takes); with JSP_DISCORD_APP_ID set it is as before.
// FIX (test15 review 6): with only the service's application the row's key is JSP_DISCORD_SERVICE (a JSP_DISCORD=1 test14 wrote is no opt-in);
// with no application at all the row is greyed and writes nothing.
static void test_discord_row()
{
    CHECK(discord_row_on(nullptr, 1, nullptr) && discord_row_on("1", 1, nullptr) && !discord_row_on("0", 1, nullptr));
    CHECK(!discord_row_on(nullptr, 2, nullptr) && !discord_row_on("1", 2, nullptr) && discord_row_on(nullptr, 2, "1") && discord_row_on("1", 2, "1"));
    CHECK(!discord_row_on(nullptr, 2, "yes") && !discord_row_on("0", 2, "1") && !discord_row_on(nullptr, 2, "0"));
    CHECK(!discord_row_on(nullptr, 0, nullptr) && !discord_row_on("1", 0, "1"));
    auto to_row = [](Flow& f, uint64_t& now) {
        press(f, B_L1, now); press(f, B_R1, now); press(f, B_R1, now);
        CHECK(f.screen == S_SETTINGS && f.set.tab == ST_DISCORD);
        while (f.set.row() != SR_DISCORD && f.set.sel < 6) press(f, B_DOWN, now);
        CHECK(f.set.row() == SR_DISCORD);
    };
    uint64_t now = 300000;
    {   // PC b of the test14 logs: a kept repsn.ini, so no JSP_DISCORD_APP_ID; the build ships online-service.ini with an application
        FakeBackend be; be.m = 0; FakeIO io; io.text = "JSP_ROLLBACK=1\n";
        Flow f; f.code_on = true; f.be = &be; f.io = &io; Snap s = snap_with(rooms_r3(), now); s.discord_app = 2; f.update(s); f.open_hub(now); f.feed(0, now);
        to_row(f, now);
        CHECK(f.set.value(SR_DISCORD) == "Off");   // was "On" while every start logged "Rich Presence off"
        press(f, B_CROSS, now); CHECK(f.set.value(SR_DISCORD) == "On");
        press(f, B_CIRCLE, now);
        CHECKF(io.text.find("JSP_DISCORD_SERVICE=1\n") != std::string::npos && io.text.find("JSP_DISCORD=") == std::string::npos && f.screen == S_HUB,
               "screen %d dlg %d msg %s text [%s]", int(f.screen), int(f.dlg), f.set.msg.c_str(), io.text.c_str());
        to_row(f, now); CHECK(f.set.value(SR_DISCORD) == "On");   // read back as On
        press(f, B_SQUARE, now); press(f, B_LEFT, now); press(f, B_CROSS, now);   // Restore defaults: as installed (Off), never an opt-in
        CHECK(f.set.value(SR_DISCORD) == "Off");
        press(f, B_CIRCLE, now); CHECK(io.text.find("JSP_DISCORD_SERVICE=0\n") != std::string::npos);
    }
    {   // test14's dormant JSP_DISCORD=1 (its Restore wrote it): the service's row reads Off, and leaving writes nothing
        FakeBackend be; be.m = 0; FakeIO io; io.text = "JSP_DISCORD=1\n";
        Flow f; f.code_on = true; f.be = &be; f.io = &io; Snap s = snap_with(rooms_r3(), now); s.discord_app = 2; f.update(s); f.open_hub(now); f.feed(0, now);
        to_row(f, now); CHECK(f.set.value(SR_DISCORD) == "Off");
        press(f, B_CIRCLE, now); CHECK(io.saves == 0);
    }
    {   // the player's JSP_DISCORD=0 and the service: On writes the opt-in and lifts the 0 (else nothing would change)
        FakeBackend be; be.m = 0; FakeIO io; io.text = "JSP_DISCORD=0\n";
        Flow f; f.code_on = true; f.be = &be; f.io = &io; Snap s = snap_with(rooms_r3(), now); s.discord_app = 2; f.update(s); f.open_hub(now); f.feed(0, now);
        to_row(f, now); CHECK(f.set.value(SR_DISCORD) == "Off");
        press(f, B_CROSS, now); press(f, B_CIRCLE, now);
        CHECK(io.text.find("JSP_DISCORD_SERVICE=1\n") != std::string::npos && io.text.find("JSP_DISCORD=1\n") != std::string::npos && io.text.find("JSP_DISCORD=0") == std::string::npos);
    }
    {   // JSP_DISCORD_APP_ID set (a fresh install's "Use <service>" click): no line reads On, and leaving writes nothing (as before)
        FakeBackend be; be.m = 0; FakeIO io; io.text = "JSP_ROLLBACK=1\nJSP_DISCORD_APP_ID=1573573702514384977\n";
        Flow f; f.code_on = true; f.be = &be; f.io = &io; Snap s = snap_with(rooms_r3(), now); s.discord_app = 1; f.update(s); f.open_hub(now); f.feed(0, now);
        to_row(f, now); CHECK(f.set.value(SR_DISCORD) == "On");
        press(f, B_CIRCLE, now); CHECK(io.saves == 0 && io.text.find("JSP_DISCORD=") == std::string::npos);
    }
    {   // no application anywhere: Off even with JSP_DISCORD=1; FIX (test15 review 6): greyed, Cross / Left / Right change nothing, nothing is written
        FakeBackend be; be.m = 0; FakeIO io; io.text = "JSP_DISCORD=1\n";
        Flow f; f.code_on = true; f.be = &be; f.io = &io; Snap s = snap_with(rooms_r3(), now); s.discord_app = 0; f.update(s); f.open_hub(now); f.feed(0, now);
        to_row(f, now); CHECK(f.set.value(SR_DISCORD) == "Off" && f.set.row_off(SR_DISCORD) && !f.set.cycles(SR_DISCORD));
        press(f, B_CROSS, now); press(f, B_RIGHT, now); press(f, B_LEFT, now); CHECK(f.set.value(SR_DISCORD) == "Off" && f.set.msg == kDiscordNoAppText);
        { const PageView v = f.view(1920, 1080); bool off = false; for (const RowV& r : v.rows) if (r.label == "Discord status") off = r.off; CHECK(off); }
        press(f, B_CIRCLE, now); CHECK(io.saves == 0 && io.text == "JSP_DISCORD=1\n");
    }
    {   // a fresh install (no line, no application): the same, and leaving writes nothing
        FakeBackend be; be.m = 0; FakeIO io; io.text = "";
        Flow f; f.code_on = true; f.be = &be; f.io = &io; Snap s = snap_with(rooms_r3(), now); s.discord_app = 0; f.update(s); f.open_hub(now); f.feed(0, now);
        to_row(f, now); press(f, B_CROSS, now); press(f, B_CIRCLE, now); CHECK(io.saves == 0 && io.text.empty());
    }
}
static void test_room_mode()
{
    uint64_t now = 300000;
    // the chips follow the setting: offer 2 -> 2 VS 2 gold; offer 1 -> 1 VS 1 gold
    for (int offer = 1; offer <= 2; offer++) {
        Flow f; f.code_on = true; FakeBackend be; FakeIO io; f.be = &be; f.io = &io;
        Snap s = snap_with(rooms_r3(), now); s.offer_mode = offer; f.update(s); f.open_hub(now); f.feed(0, now);
        press(f, B_R1, now); press(f, B_LEFT, now); CHECK(f.zone == Z_SIDE && f.side == 0 && f.create_mode == offer);
        const PageView v = f.view(1920, 1080);
        CHECK(chip_kind(v, "1 VS 1") == (offer == 1 ? 0 : 1) && chip_kind(v, "2 VS 2") == (offer == 1 ? 1 : 0));
        CHECKF(v.help.find("the joiner's game must agree") != std::string::npos, "help: %s", v.help.c_str());
    }
    // Left / Right switches the chip, Cross creates with it; the glue's write: the key in the file and set live
    {
        Flow f; f.code_on = true; FakeBackend be; FakeIO io; io.text = "RES_SCALE=2\n"; f.be = &be; f.io = &io;
        f.update(snap_with(rooms_r3(), now)); f.open_hub(now); f.feed(0, now);
        press(f, B_R1, now); press(f, B_LEFT, now); CHECK(f.create_mode == 2);
        press(f, B_RIGHT, now); CHECK(f.create_mode == 1 && f.zone == Z_SIDE && f.side == 0);   // Right switches, it does not leave the tile
        { const PageView v = f.view(1920, 1080); CHECK(chip_kind(v, "1 VS 1") == 0 && chip_kind(v, "2 VS 2") == 1 && v.help.find("the joiner's game must agree") != std::string::npos); }
        f.take();
        press(f, B_CROSS, now);
        const auto a = acts(f); CHECK(a.size() == 1 && a[0].go == Go::Create && a[0].mode == 1);
        std::string err;
        CHECK(write_room_mode(io, a[0].mode, err) && io.saves == 1);
        CHECKF(io.text == "RES_SCALE=2\nJSP_ONLINE_MODE=1v1\n", "%s", io.text.c_str());
        CHECK(io.lives.size() == 1 && io.lives[0] == "JSP_ONLINE_MODE=1v1");
        press(f, B_LEFT, now); CHECK(f.create_mode == 2);
        press(f, B_SQUARE, now); { const auto b = acts(f); CHECK(b.size() == 1 && b[0].mode == 2); CHECK(write_room_mode(io, b[0].mode, err)); }
        CHECK(io.text == "RES_SCALE=2\nJSP_ONLINE_MODE=2v2\n" && io.lives.back() == "JSP_ONLINE_MODE=2v2");
        // the Netcode tab shows the same key, and the hub follows what it saves
        press(f, B_R1, now); CHECK(f.screen == S_SETTINGS); press(f, B_R1, now); CHECK(f.set.tab == ST_NETCODE);
        while (f.set.row() != SR_MODE) press(f, B_DOWN, now);
        CHECK(f.set.value(SR_MODE) == "2 vs 2" && f.set.label(SR_MODE) == "Room mode"); { const PageView v = f.view(1920, 1080); CHECK(v.help.find("the joiner's game must agree") != std::string::npos); }
        press(f, B_RIGHT, now); CHECK(f.set.value(SR_MODE) == "1 vs 1" && f.set.msg.find("the joiner's game must agree") != std::string::npos);
        press(f, B_CIRCLE, now);
        CHECKF(io.text == "RES_SCALE=2\nJSP_ONLINE_MODE=1v1\n", "%s", io.text.c_str());
        CHECK(io.lives.back() == "JSP_ONLINE_MODE=1v1" && f.screen == S_HUB && f.create_mode == 1);
        // a non-Create action carries no mode
        f.take(); press(f, B_TRIANGLE, now); { const auto c = acts(f); CHECK(!c.empty() && c[0].mode == 0); }
    }
    // a file that says 1v1 opens the row at 1 vs 1 (the reader's rule: "1v1" or "1")
    {
        Flow f; f.code_on = true; FakeBackend be; be.m = 0; FakeIO io; io.text = "JSP_ONLINE_MODE=1\n"; f.be = &be; f.io = &io;
        f.update(snap_with(rooms_r3(), now)); f.open_hub(now); f.feed(0, now);
        press(f, B_L1, now); press(f, B_R1, now); CHECK(f.set.value(SR_MODE) == "1 vs 1");
    }
    // JSP_ONLINE_1V1=0: 1 vs 1 greyed, Left / Right refused with the reason, Create stays 2 vs 2, the row cannot be switched
    {
        Flow f; f.code_on = true; FakeBackend be; be.m = 0; FakeIO io; io.text = "JSP_ONLINE_MODE=1v1\n"; f.be = &be; f.io = &io;
        Snap s = snap_with(rooms_r3(), now); s.offer_mode = 1; s.one_ok = false; f.update(s); f.open_hub(now); f.feed(0, now);
        CHECK(f.create_mode == 2);
        press(f, B_R1, now); press(f, B_LEFT, now);
        { const PageView v = f.view(1920, 1080); CHECK(chip_kind(v, "1 VS 1") == 2 && chip_kind(v, "2 VS 2") == 0);
          CHECKF(v.help.find("1 vs 1 is switched off on this PC") != std::string::npos, "help: %s", v.help.c_str()); }
        press(f, B_RIGHT, now); CHECK(f.create_mode == 2 && f.msg.find("1 vs 1 is switched off on this PC") != std::string::npos);
        f.take(); press(f, B_CROSS, now); { const auto a = acts(f); CHECK(a.size() == 1 && a[0].mode == 2); }
        press(f, B_R1, now); press(f, B_R1, now); CHECK(f.set.tab == ST_NETCODE);
        while (f.set.row() != SR_MODE) press(f, B_DOWN, now);
        CHECK(f.set.value(SR_MODE).find("1 vs 1 off") != std::string::npos);
        press(f, B_RIGHT, now); CHECK(f.set.msg.find("1 vs 1 is switched off on this PC") != std::string::npos && !f.set.extras_edited());
        press(f, B_CIRCLE, now); CHECK(io.saves == 0 && io.lives.empty() && f.create_mode == 2);
    }
    // the reader rules match lane K's
    CHECK(extra_on(extra_index(SR_MODE), "1v1") && extra_on(extra_index(SR_MODE), "1") && !extra_on(extra_index(SR_MODE), "2v2") && !extra_on(extra_index(SR_MODE), nullptr));
}

static void test_gate()
{
    // switch off (the default) and the other gates: nothing installs, so the pad chain, the overlay and the menus are untouched
    CHECK(!install_menu_b(nullptr, true, true) && !install_menu_b("0", true, true) && !install_menu_b("yes", true, true) && !install_menu_b("1 ", true, true));
    CHECK(!install_menu_b("1", false, true) && !install_menu_b("1", true, false) && install_menu_b("1", true, true));
    CHECK(settings_editable(nullptr) && settings_editable("1") && settings_editable("") && !settings_editable("0") && !settings_editable("0 "));
    // a gate that never closed a page passes every report unchanged (the closed path of the filter is the identity until a page was open)
    {
        Gate g; uint32_t r = 12345;
        bool same = true;
        for (int i = 0; i < 2000; i++) {
            r = r * 1664525u + 1013904223u;
            uint16_t b = uint16_t(r >> 8), lx = uint16_t((r >> 3) & 0xFF), ly = uint16_t((r >> 17) & 0xFF);
            const uint16_t b0 = b, x0 = lx, y0 = ly;
            g.release(uint32_t(i % 8), &b, &lx, &ly);
            same = same && b == b0 && lx == x0 && ly == y0;
        }
        CHECK(same);
    }
    // release: what is held when the page closes stays hidden until let go; other buttons and later presses pass; the stick the same
    {
        Gate g; g.closed();
        uint16_t b = B_CIRCLE | B_L1, lx = 0x10, ly = 0x80;
        g.release(0, &b, &lx, &ly); CHECK(b == 0 && lx == 0x80 && ly == 0x80);
        b = B_CIRCLE | B_DOWN; lx = 0x10; g.release(0, &b, &lx, &ly); CHECK(b == B_DOWN && lx == 0x80);   // a new press passes; Circle still held
        b = B_DOWN; lx = 0x80; g.release(0, &b, &lx, &ly); CHECK(b == B_DOWN && lx == 0x80);                // Circle and the stick let go
        b = B_CIRCLE; lx = 0x10; g.release(0, &b, &lx, &ly); CHECK(b == B_CIRCLE && lx == 0x10);            // pressed again: a real press
        uint16_t c = B_CROSS, cx = 0x80, cy = 0x80; g.release(3, &c, &cx, &cy); CHECK(c == 0);              // every port, not only 0
        c = 0; g.release(3, &c, &cx, &cy); c = B_CROSS; g.release(3, &c, &cx, &cy); CHECK(c == B_CROSS);
        uint16_t z = 1; g.release(99, &z, &cx, &cy); CHECK(z == 1);                                          // a port out of range: untouched
    }
    // open: input dropped until shown; a drive this page did not start closes it; the main list gone 500 ms closes the hub (not the
    // settings page from Port Settings, which has no main list under it)
    {
        Gate g; g.opened(1000, true, false);
        CHECK(g.open_tick(1000, false, false, true) == Gate::DROP && g.open_tick(1010, true, false, true) == Gate::FEED);
        CHECK(g.open_tick(1020, true, true, true) == Gate::CLOSE_DRIVE);
        Gate h; h.opened(1000, true, false);
        CHECK(h.open_tick(1000, true, false, false) == Gate::FEED && h.open_tick(1400, true, false, false) == Gate::FEED);
        CHECK(h.open_tick(1450, true, false, true) == Gate::FEED && h.open_tick(1500, true, false, false) == Gate::FEED);   // came back: counts again
        CHECK(h.open_tick(1999, true, false, false) == Gate::FEED && h.open_tick(2000, true, false, false) == Gate::CLOSE_LIST);
        Gate s; s.opened(1000, false, false);
        CHECK(s.open_tick(1000, true, false, false) == Gate::FEED && s.open_tick(9000, true, false, false) == Gate::FEED);
        // not on screen yet: Circle still leaves (a held Circle from before does not); after kDropMaxMs input counts anyway
        Gate d; d.opened(1000, true, false);
        CHECK(d.open_tick(1000, false, false, true, B_CIRCLE) == Gate::DROP);   // held since before the open: no press
        CHECK(d.open_tick(1016, false, false, true, 0) == Gate::DROP && d.open_tick(1032, false, false, true, B_CROSS) == Gate::DROP);
        CHECK(d.open_tick(1048, false, false, true, B_CIRCLE) == Gate::CLOSE_USER);
        Gate e; e.opened(1000, true, false);
        CHECK(e.open_tick(1000 + kDropMaxMs - 1, false, false, true) == Gate::DROP && e.open_tick(1000 + kDropMaxMs, false, false, true) == Gate::FEED);
    }
    // a filter that runs before the menus' own (JSP_ROLLBACK_PICK's) masks the report; the menus' filter then does not mask it twice
    // (a second pass would see the masked report as "let go" and free the button)
    {
        Gate g; g.closed();
        uint16_t b = B_CIRCLE, lx = 0x80, ly = 0x80;
        g.release_first(0, &b, &lx, &ly); CHECK(b == 0);
        g.release(0, &b, &lx, &ly); CHECK(b == 0 && g.holding(0));
        b = B_CIRCLE; g.release_first(0, &b, &lx, &ly); g.release(0, &b, &lx, &ly); CHECK(b == 0 && g.holding(0));   // still held: still hidden
        b = 0; g.release_first(0, &b, &lx, &ly); g.release(0, &b, &lx, &ly); CHECK(!g.holding(0));
        b = B_CIRCLE; g.release_first(0, &b, &lx, &ly); g.release(0, &b, &lx, &ly); CHECK(b == B_CIRCLE);
    }
    // the join target: given up when the drive ends without joining, kept while it runs, never another request's room
    {
        Gate g; g.join_set(7); g.join_driving();
        CHECK(!g.join_tick(true, 1, 7) && g.join_room() == 7);
        CHECK(g.join_tick(false, 2, 7) && g.join_room() == 0);   // stopped (player input, the 60 s limit): still pointed at room 7
        g.join_set(7); g.join_driving(); CHECK(!g.join_tick(false, 0, 0));   // J joined: join_done(1) already cleared it
        g.join_set(7); g.join_driving(); CHECK(!g.join_tick(false, 1, 9));   // a later Discord Join's room 9: not ours to drop
        g.join_set(7); CHECK(g.join_tick(false, 1, 7));                     // the drive was refused: dropped at once
    }
    // the whole path: open on Cross, the Cross held into the page is no press; Circle held to leave never reaches the game
    {
        FakeGame game; GlueSim s; s.game = &game; s.f.update(snap_with(rooms_r3(), 5000));
        uint64_t now = 5000;
        CHECK(s.frame(0, B_CROSS, now) == 0 && s.f.open);   // the game never sees the Cross that opened the hub
        CHECK(s.frame(1, B_TRIANGLE, now) == 0);              // other ports read empty while open
        now += 16; s.frame(0, 0, now);
        now += 16; s.frame(0, B_CROSS, now);                  // before the page is on screen: dropped (no blind Quick Play)
        CHECK(s.f.dlg == D_NONE && s.f.open);
        game.shown = true;
        now += 16; s.frame(0, 0, now);
        now += 16; s.frame(0, B_CIRCLE, now);                 // Leave
        CHECK(!s.f.open);
        for (int i = 0; i < 5; i++) { now += 16; CHECK(s.frame(0, B_CIRCLE, now) == 0); }   // held: the menus behind never get a Back
        uint16_t lx = 0; CHECK(s.frame(2, B_CIRCLE | B_SQUARE, now, &lx, 0x05, 0x80) == 0 && lx == 0x80);   // port 2 held Circle, Square and the stick too
        now += 16; CHECK(s.frame(0, 0, now) == 0);
        now += 16; CHECK(s.frame(0, B_CIRCLE, now) == B_CIRCLE);   // a new press is the game's again
        CHECK(!s.f.open);
    }
    // a hand-off script's own Cross on the main list's Online Battle row (the "X" of its steps) never opens the hub: only the player's does
    {
        FakeGame game; GlueSim s; s.game = &game; s.f.update(snap_with(rooms_r3(), 5000));
        uint64_t now = 5000;
        for (int i = 0; i < 6; i++) { s.inject = (i & 1) ? B_CROSS : 0; now += 16; CHECK(s.frame(0, 0, now) == s.inject && !s.f.open); }
        s.inject = 0; now += 16; s.frame(0, B_CROSS, now); CHECK(s.f.open);
    }
    // a Discord Join drive starting under the hub closes it; the main menu going away closes it
    {
        FakeGame game; GlueSim s; s.game = &game; s.f.update(snap_with(rooms_r3(), 5000));
        uint64_t now = 5000;
        s.frame(0, B_CROSS, now); game.shown = true;
        now += 16; s.frame(0, 0, now); CHECK(s.f.open);
        game.nav = true; now += 16; s.frame(0, 0, now); CHECK(!s.f.open);
        FakeGame g2; GlueSim t; t.game = &g2; t.f.update(snap_with(rooms_r3(), 5000));
        now = 5000; t.frame(0, B_CROSS, now); g2.shown = true; now += 16; t.frame(0, 0, now);
        g2.main_list = false;
        for (int i = 0; i < 20; i++) { now += 16; t.frame(0, 0, now); }
        CHECK(t.f.open);   // 320 ms: a flicker is not the game moving on
        for (int i = 0; i < 20; i++) { now += 16; t.frame(0, 0, now); }
        CHECK(!t.f.open);
    }
    // a room from the list, then the player takes the pad back mid-drive: the join target is given up (the game's own Search lists every room)
    {
        FakeGame game; GlueSim s; s.game = &game; s.f.update(snap_with(rooms_r3(), 5000));
        uint64_t now = 5000;
        s.frame(0, B_CROSS, now); game.shown = true;
        now += 16; s.frame(0, 0, now);
        now += 16; s.frame(0, B_R1, now); now += 16; s.frame(0, 0, now);   // Rooms tab, the list
        now += 16; s.frame(0, B_CROSS, now);
        CHECK(!s.f.open && game.join_room == 6 && game.join_state == 1 && s.g.join_room() == 6);
        now += 16; s.frame(0, 0, now); CHECK(game.join_dones == 0);   // driving
        game.nav = false;                                            // the player pressed Up: the drive stopped before J
        now += 16; s.frame(0, 0, now); CHECK(game.join_dones == 1 && game.join_state == 0 && s.g.join_room() == 0);
    }
}
static void test_review_flow()
{
    uint64_t now = 400000;
    // Quick Play started at the pad's clock while the last snap is older (in-game run t14-menub-1): it waits, the no-room dialog does not
    // come at once from a wrapped-round difference
    {
        Flow f; f.code_on = true; jor::RoomList L2; L2.requested(now); Snap s0 = snap_with(L2, now - 500); f.update(s0); f.open_hub(now); f.feed(0, now);
        f.feed(B_CROSS, now);   // feed's clock is ahead of f.snap.now
        CHECK(f.dlg == D_LOADING && !has(acts(f), Go::Create));
        Snap s1 = f.snap; s1.now = now + kQuickWaitMs - 1; f.update(s1); CHECK(f.dlg == D_LOADING);
        s1.now = now + kQuickWaitMs; f.update(s1); CHECK(f.dlg == D_NOROOM);
        CHECK(ms_since(5, 10) == 0 && ms_since(10, 5) == 5);
        Flow g; g.code_on = true; g.update(snap_with(rooms_r3(now), now - 2000)); g.open_hub(now); g.feed(0, now + 1000);   // input at a later clock than the snap
        Snap s2 = g.snap; g.update(s2); CHECK(!has(acts(g), Go::Leave));                                       // no wrapped idle
    }
    // idle leave on every screen and dialog but Quick Play's own wait
    {
        Flow f; f.code_on = true; f.update(snap_with(rooms_r3(now), now)); f.open_hub(now); f.feed(0, now);
        press(f, B_DOWN, now); press(f, B_CROSS, now); CHECK(f.screen == S_CODE);
        Snap s = f.snap; s.now = now + kIdleLeaveMs; f.update(s); CHECK(has(acts(f), Go::Leave));
    }
    {
        Flow f; f.code_on = true; jor::RoomList L2; L2.requested(now); f.update(snap_with(L2, now)); f.open_hub(now); f.feed(0, now);
        press(f, B_CROSS, now); CHECK(f.dlg == D_LOADING);
        Snap s = f.snap; s.now = f.dlg_since + kQuickWaitMs - 1; f.update(s); CHECK(!has(acts(f), Go::Leave) && f.dlg == D_LOADING);
        s.now = f.dlg_since + kQuickWaitMs; f.update(s); CHECK(f.dlg == D_NOROOM);   // no input since: the no-room dialog
        s.now = now + kIdleLeaveMs + 100; f.update(s); CHECK(has(acts(f), Go::Leave));
    }
    {   // Settings: saved as on Circle, then the hub closes; from Port Settings it goes back there
        FakeBackend be; be.m = 0; FakeIO io; io.text = "JSP_ROLLBACK=1\n";
        Flow f; f.code_on = true; f.be = &be; f.io = &io; f.update(snap_with(rooms_r3(now), now)); f.open_hub(now); f.feed(0, now);
        press(f, B_L1, now); press(f, B_R1, now);
        while (f.set.row() != SR_BADGE) press(f, B_DOWN, now);
        press(f, B_RIGHT, now); CHECK(io.saves == 0);
        Snap s = f.snap; s.now = now + kIdleLeaveMs; f.update(s);
        CHECK(has(acts(f), Go::Leave) && io.text.find("JSP_ROLLBACK_BADGE=1") != std::string::npos);
        Flow p; p.be = &be; p.io = &io; p.open_settings_only(now); p.feed(0, now);
        Snap t = p.snap; t.now = now + kIdleLeaveMs; p.update(t); CHECK(has(acts(p), Go::BackToPortMenu));
        // a text picker open (an address being typed): never cut off by the idle leave
        Flow k; k.be = &be; k.io = &io; k.update(snap_with(rooms_r3(now), now)); k.open_hub(now); k.feed(0, now);
        press(k, B_L1, now);
        while (k.set.row() != jpm::ROW_NAME && k.set.sel < 5) press(k, B_DOWN, now);
        press(k, B_CROSS, now); CHECK(k.set.editing());
        Snap kv = k.snap; kv.now = now + 3 * kIdleLeaveMs; k.update(kv); CHECK(!has(acts(k), Go::Leave) && k.set.editing() && k.screen == S_SETTINGS);
        // a change that fails the save check: the page stays open with it and says so (nothing dropped)
        FakeBackend bb; bb.m = 0; FakeIO bi; bi.text = "JSP_ROLLBACK=1\nJSP_ROLLBACK_JOIN=1.2.3\n";
        Flow u2; u2.be = &bb; u2.io = &bi; u2.update(snap_with(rooms_r3(now), now)); u2.open_hub(now); u2.feed(0, now);
        press(u2, B_L1, now); press(u2, B_R1, now); press(u2, B_DOWN, now); press(u2, B_RIGHT, now); press(u2, B_LEFT, now);
        CHECK(u2.set.edited());
        Snap uv = u2.snap; uv.now = now + kIdleLeaveMs; u2.update(uv);
        CHECK(!has(acts(u2), Go::Leave) && u2.open && u2.screen == S_SETTINGS && u2.dlg == D_UNSAVED && u2.set.edited() && bi.saves == 0);
        Flow q; q.idle_ms = 0; q.open_hub(now); q.feed(0, now);
        Snap u = q.snap; u.now = now + 10 * kIdleLeaveMs; q.update(u); CHECK(!has(acts(q), Go::Leave));   // 0 = never
    }
    // Restore defaults on Netcode keeps the Direct IP address and the port, and says so
    {
        FakeBackend be; be.m = 0; FakeIO io; io.text = "JSP_ROLLBACK=1\nJSP_ROLLBACK_JOIN=10.0.0.5:7000\nJSP_ROLLBACK_LISTEN=7100\n";
        Flow f; f.code_on = true; f.be = &be; f.io = &io; f.update(snap_with(rooms_r3(now), now)); f.open_hub(now); f.feed(0, now);
        press(f, B_L1, now); press(f, B_R1, now);
        const std::string join = f.set.m.rb.join, port = f.set.m.rb.port;
        CHECK(join == "10.0.0.5:7000");
        f.set.restore(ST_NETCODE);
        CHECK(f.set.m.rb.join == join && f.set.m.rb.port == port);
        CHECK(std::string(Settings::restore_text(ST_NETCODE)).find("Your netcode and room mode stay") != std::string::npos);
    }
    // Join with Code for a room that is not in the list: the server is asked, and its answer decides
    {
        const std::string server = "repsn.example.net";
        auto list_with = [&](uint64_t at, bool with99, const char* host) {
            jor::Context c; c.own_build = kBuild; c.max_players_setting = 4;
            jor::RoomList L(c); jor::WirePage p; p.total = with99 ? 2 : 1;
            p.rooms = { wroom(6, "Hokage", 3, 4, "2v2", "Hokage Dojo") };
            if (with99) p.rooms.push_back(wroom(99, host, 1, 2, "1v1", "friends"));
            L.requested(at); L.apply(p, 0, at);
            return L;
        };
        auto typed = [&](Flow& f, const std::string& code) { f.screen = S_CODE; f.code = code; f.code_pos = int(code.size()) - 1; };
        const std::string code = jocode::encode(server, 99, "Friend_1");
        {   // listed after the refresh, right host: joined
            Flow f; f.code_on = true; f.update(snap_with(list_with(now - 5000, false, ""), now)); f.open_hub(now); f.feed(0, now);
            typed(f, code); press(f, B_CROSS, now);
            std::vector<Action> a = acts(f); CHECK(has(a, Go::Refresh) && !has(a, Go::JoinRoom) && f.code_check);
            const uint64_t asked = f.code_check;
            press(f, B_DOWN, now); CHECK(f.code == code);   // the code stays as typed while asking
            Snap s = snap_with(list_with(asked - 1, true, "Friend_1"), now); f.update(s); CHECK(!has(acts(f), Go::JoinRoom) && f.code_check);   // older than the question
            s = snap_with(list_with(asked + 5, true, "Friend_1"), now + 10); f.update(s);
            CHECK(has(acts(f), Go::JoinRoom, 99) && !f.code_check);
        }
        {   // the server's answer has another host in room 99: refused
            Flow f; f.code_on = true; f.update(snap_with(list_with(now - 5000, false, ""), now)); f.open_hub(now); f.feed(0, now);
            typed(f, code); press(f, B_CROSS, now); acts(f);
            f.update(snap_with(list_with(now + 1000, true, "Someone_2"), now + 1000));
            CHECK(!has(acts(f), Go::JoinRoom) && f.msg.find("out of date") != std::string::npos);
        }
        {   // not in the answer: refused; no answer at all: says so after 12 s
            Flow f; f.code_on = true; f.update(snap_with(list_with(now - 5000, false, ""), now)); f.open_hub(now); f.feed(0, now);
            typed(f, code); press(f, B_CROSS, now); acts(f);
            f.update(snap_with(list_with(now + 1000, false, ""), now + 1000));
            CHECK(!has(acts(f), Go::JoinRoom) && f.msg.find("not open") != std::string::npos);
            Flow g; g.code_on = true; g.update(snap_with(list_with(now - 5000, false, ""), now)); g.open_hub(now); g.feed(0, now);
            typed(g, code); press(g, B_CROSS, now); acts(g); CHECK(g.code_check);
            Snap s = snap_with(list_with(now - 5000, false, ""), g.code_check + kCodeCheckMs - 1); g.update(s); CHECK(g.code_check);
            s.now = g.code_check + kCodeCheckMs; g.update(s);
            CHECK(!has(acts(g), Go::JoinRoom) && g.msg.find("did not answer") != std::string::npos && !g.code_check);
        }
        {   // a close during the wait (a drive, the main list gone) or a new visit to the Code screen forgets the question
            Flow g; g.code_on = true; g.update(snap_with(list_with(now - 5000, false, ""), now)); g.open_hub(now); g.feed(0, now);
            typed(g, code); press(g, B_CROSS, now); acts(g); CHECK(g.code_check);
            g.close("test"); CHECK(!g.code_check);
            g.open_hub(now); g.feed(0, now); typed(g, code); press(g, B_CROSS, now); acts(g); CHECK(g.code_check);
            g.screen = S_HUB; g.hub_tab = HT_PLAY; g.zone = Z_MAIN; g.tile = T_CODE; press(g, B_CROSS, now);   // back on the hub without Circle
            CHECK(g.screen == S_CODE && !g.code_check && g.code.empty());
        }
        {   // no room list in this build: joined unchecked, as before (the J step gives up safely on a gone room)
            Flow f; f.code_on = true; Snap s0 = snap_with(list_with(now - 5000, false, ""), now); s0.list_on = false; f.update(s0); f.open_hub(now); f.feed(0, now);
            typed(f, code); press(f, B_CROSS, now); CHECK(has(acts(f), Go::JoinRoom, 99));
        }
    }
}

static void test_misc()
{
    CHECK(stick_buttons(128, 128, 0) == 0 && stick_buttons(40, 128, 0) == B_LEFT && stick_buttons(250, 10, 0) == (B_RIGHT | B_UP));
    CHECK(stick_buttons(128 + 50, 128, 0) == 0 && stick_buttons(128 + 50, 128, B_RIGHT) == B_RIGHT);   // hysteresis
    CHECK(menu_b_on("1") && !menu_b_on(nullptr) && !menu_b_on("") && !menu_b_on("0") && !menu_b_on("yes") && !menu_b_on("10"));
    // names in the ASCII-only menu fonts: the apostrophe kept, accents folded, curly quotes straightened, the rest one '?' per character
    CHECK(fold_latin("nathost's room") == "nathost's room");
    CHECK(fold_latin("Jos\xC3\xA9 \xC3\x91\xC3\xBA\xC3\xB1" "ez") == "Jose Nunez");               // José Ñúñez
    CHECK(fold_latin("Bj\xC3\xB6rn \xC5\x81\xC3\xB3" "d\xC5\xBA") == "Bjorn Lodz");                // Björn Łódź
    CHECK(fold_latin("nathost\xE2\x80\x99s \xE2\x80\x9C" "den\xE2\x80\x9D \xE2\x80\x94 ok\xE2\x80\xA6") == "nathost's \"den\" - ok...");
    CHECK(fold_latin("\xE6\x9D\xB1\xE4\xBA\xAC x") == "?? x" && fold_latin("\xF0\x9F\x98\x80!") == "?!");   // CJK, an emoji
    CHECK(fold_latin("a\xC3") == "a?" && fold_latin("\x80z") == "?z" && fold_latin("tab\there") == "tab?here");   // cut, stray, control
    // the hub opens only with the switch on, on the main list's Online Battle row, on a Cross press, when no hand-off is driving the menus
    CHECK(open_hub_now(true, true, true, 4, true, false));
    CHECK(!open_hub_now(false, true, true, 4, true, false));   // switch off: the game's own Online Battle, untouched
    CHECK(!open_hub_now(true, false, true, 4, true, false) && !open_hub_now(true, true, false, 4, true, false) && !open_hub_now(true, true, true, 3, true, false));
    CHECK(!open_hub_now(true, true, true, 4, false, false) && !open_hub_now(true, true, true, 4, true, true));
    // the hand-off scripts start where the hub was opened (the main list, Online Battle highlighted) and end on the game's own screen
    CHECK(std::string(nav_script(Go::Ranked)) == "home battle row4 X~sub4@7000 w2500 X end");
    CHECK(std::string(nav_script(Go::Create)) == "home battle row4 X~sub4@7000 w2500 D w1000 X w3000 X end");
    CHECK(std::string(nav_script(Go::Search)) == "home battle row4 X~sub4@7000 w2500 D w1000 X w4000 D w1000 X end");
    CHECK(std::string(nav_script(Go::JoinRoom)) == "home battle row4 X~sub4@7000 w2500 D w1000 X w4000 D w1000 J end");
    CHECK(nav_script(Go::Leave) == nullptr && nav_script(Go::Refresh) == nullptr);
    // tab helpers
    CHECK(Flow::next_tab(HT_ROOMS, 1, kHubTabs, hub_tab_enabled) == HT_SETTINGS && Flow::next_tab(HT_SETTINGS, -1, kHubTabs, hub_tab_enabled) == HT_ROOMS);
    CHECK(Flow::next_tab(2, 1, jor::kTabs, Flow::filter_enabled) == 0);
}

// ---- the painter --------------------------------------------------------------------------------------------------------------------
static std::vector<std::pair<std::string, PageView>> screens(int W, int H)
{
    std::vector<std::pair<std::string, PageView>> v;
    uint64_t now = 300000;
    FakeBackend* be = new FakeBackend(); FakeIO* io = new FakeIO(); io->text = "JSP_ROLLBACK=1\n";
    io->env["JSP_ROLLBACK"] = "1"; io->env["PS3_NET_ONLINE"] = "1";
    Flow f; f.code_on = true; f.be = be; f.io = io;
    Snap s = snap_with(rooms_r3(now - 3000), now); s.recent_on = true;
    s.recent = { { "Kurosaki_88", "1 vs 1", "2 min ago" }, { "nathost", "2 vs 2", "today" }, { "SaiyanSoul", "1 vs 1", "yesterday" }, { "gintoki_fan", "2 vs 2", "2 days ago" } };
    f.update(s); f.open_hub(now); f.feed(0, now);
    v.push_back({ "hub_play", f.view(W, H) });
    press(f, B_R1, now); v.push_back({ "hub_rooms", f.view(W, H) });
    press(f, B_LEFT, now); press(f, B_RIGHT, now); v.push_back({ "hub_rooms_create_1v1", f.view(W, H) });   // the Create tile, 1 VS 1 chosen
    press(f, B_LEFT, now); press(f, B_DOWN, now); press(f, B_CROSS, now); press(f, B_DOWN, now); v.push_back({ "rooms_page", f.view(W, H) });
    press(f, B_CIRCLE, now); press(f, B_R1, now); press(f, B_DOWN, now); v.push_back({ "settings_connection", f.view(W, H) });
    press(f, B_R1, now); v.push_back({ "settings_netcode", f.view(W, H) });
    while (f.set.row() != SR_MODE) press(f, B_DOWN, now);
    v.push_back({ "settings_netcode_mode", f.view(W, H) });
    press(f, B_R1, now); v.push_back({ "settings_discord", f.view(W, H) });
    press(f, B_R1, now); v.push_back({ "settings_about", f.view(W, H) });
    press(f, B_CIRCLE, now); press(f, B_L1, now);
    // empty rooms
    Flow e; jor::Context c; jor::RoomList L(c); jor::WirePage p; L.requested(now); L.apply(p, 0, now);
    e.update(snap_with(L, now)); e.open_hub(now); e.feed(0, now); press(e, B_R1, now); press(e, B_DOWN, now); press(e, B_CROSS, now);
    v.push_back({ "rooms_empty", e.view(W, H) });
    // JSP_ONLINE_1V1=0: 1 VS 1 greyed on the Create tile
    Flow o; Snap so = snap_with(rooms_r3(now - 3000), now); so.one_ok = false; o.update(so); o.open_hub(now); o.feed(0, now);
    press(o, B_R1, now); press(o, B_LEFT, now); v.push_back({ "hub_rooms_1v1_off", o.view(W, H) });
    // loading and error over the hub
    Flow d; jor::RoomList L2; L2.requested(now); d.update(snap_with(L2, now)); d.open_hub(now); d.feed(0, now); press(d, B_CROSS, now);
    Snap s4 = d.snap; s4.now = now + 4200; d.update(s4); v.push_back({ "hub_loading", d.view(W, H) });
    L2.failed("timed out"); s4.list = L2; s4.now += kQuickErrorMs; d.update(s4); v.push_back({ "hub_error", d.view(W, H) });
    Flow k; k.update(snap_with(rooms_r3(), now)); k.open_hub(now); k.feed(0, now); press(k, B_DOWN, now); press(k, B_CROSS, now);
    k.code = "7KQ2"; k.code_pos = 4; v.push_back({ "join_code", k.view(W, H) });
    // the tab component's four states
    PageView t = f.view(W, H); t.tabs = { { "Active", TAB_ACTIVE }, { "Inactive", TAB_INACTIVE }, { "Focused", TAB_FOCUSED }, { "Disabled", TAB_DISABLED } };
    t.title = "Tab component"; t.status = "status"; v.push_back({ "tab_sheet", t });
    return v;
}
static void test_paint()
{
    const jpui::Jmf font = synth_jmf();
    const jponl::OnlineArt art = placeholder_art();
    for (int W : { 1920, 2560 }) {
        for (const auto& sv : screens(W, 1080)) {
            Canvas c; c.make(W, 1080);
            PaintCache pc; Res r; r.jmf = &font; r.online = &art;
            Painter P(c, r, pc);
            P.paint(sv.second);
            float amin = 1; double sum = 0;
            for (size_t i = 0; i < size_t(c.w) * c.h; i++) { amin = std::min(amin, c.c[i * 4 + 3]); sum += c.c[i * 4]; }
            CHECKF(amin > 0.999f, "%s %d: transparent pixels (alpha %.3f)", sv.first.c_str(), W, amin);
            CHECK(sum > 0);
            if (sv.first == "hub_loading") {   // the busy icon's place is inside the dialog
                const Rect b = busy_rect(sv.second, W, 1080);
                const Frame f = frame_for(W, 1080);
                CHECK(b.w > 100 && b.x > f.X(dialog_box(kLoadW, kLoadH).x) && b.y > f.Y(300) && b.y + b.h < f.Y(300 + kLoadH));
                Canvas bc; bc.make(b.w, b.h); paint_busy(bc, 3, nullptr);
                CHECK(bc.c[(size_t(b.h / 2) * b.w + b.w / 2) * 4 + 3] == 0.0f);   // the ring's centre stays clear
                // the dialog repainted with only its timer changed: the blurred base is reused
                PageView v2 = sv.second; v2.dlg.timer = "0:05";
                P.paint(v2); CHECK(pc.blurs == 1 && pc.paints == 2);
            }
        }
    }
    // the focused tile is the only saturated thing: its middle is gold, an unfocused one is dark glass
    const auto sv = screens(1920, 1080);
    Canvas c; c.make(1920, 1080); PaintCache pc; Res r; r.jmf = &font; Painter P(c, r, pc); P.paint(sv[0].second);
    auto at = [&](float x, float y, int k) { const float* d = &c.c[(size_t(y) * c.w + size_t(x)) * 4]; return d[k] / std::max(d[3], 1e-6f) * 255; };
    const Para t0 = tile(0), t3 = tile(3);
    CHECKF(at(t0.x + 300, t0.y + 180, 0) > 180 && at(t0.x + 300, t0.y + 180, 2) < 140, "focused tile %f %f", at(t0.x + 300, t0.y + 180, 0), at(t0.x + 300, t0.y + 180, 2));
    CHECKF(at(t3.x + 300, t3.y + 180, 0) < 90, "unfocused tile %f", at(t3.x + 300, t3.y + 180, 0));
    // keys: every screen draws something different
    std::map<std::string, int> keys;
    for (const auto& x : sv) keys[x.second.key()]++;
    CHECK(keys.size() == sv.size());
}

// ---- desk render (placeholder art only) ------------------------------------------------------------------------------------------------
static uint32_t crc_tab[256];
static uint32_t crc32(const uint8_t* p, size_t n, uint32_t c = 0xFFFFFFFFu)
{
    if (!crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t v = i; for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1; crc_tab[i] = v; }
    for (size_t i = 0; i < n; i++) c = crc_tab[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c;
}
static bool write_png(const std::string& path, int w, int h, const std::vector<uint8_t>& rgba)
{
    std::vector<uint8_t> raw; raw.reserve(size_t(h) * (size_t(w) * 3 + 1));
    for (int y = 0; y < h; y++) { raw.push_back(0); for (int x = 0; x < w; x++) { const uint8_t* p = &rgba[(size_t(y) * w + x) * 4]; raw.push_back(p[0]); raw.push_back(p[1]); raw.push_back(p[2]); } }
    std::vector<uint8_t> z = { 0x78, 0x01 };
    uint32_t a = 1, b = 0;
    for (uint8_t v : raw) { a = (a + v) % 65521; b = (b + a) % 65521; }
    for (size_t i = 0; i < raw.size(); i += 65535) {
        const size_t n = std::min<size_t>(65535, raw.size() - i);
        z.push_back(i + n >= raw.size() ? 1 : 0); z.push_back(uint8_t(n)); z.push_back(uint8_t(n >> 8)); z.push_back(uint8_t(~n)); z.push_back(uint8_t(~n >> 8));
        z.insert(z.end(), raw.begin() + long(i), raw.begin() + long(i + n));
    }
    const uint32_t ad = (b << 16) | a;
    for (int k = 3; k >= 0; k--) z.push_back(uint8_t(ad >> (8 * k)));
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    auto be32 = [&](uint32_t v) { uint8_t q[4] = { uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v) }; std::fwrite(q, 1, 4, fp); };
    auto chunk = [&](const char* t, const std::vector<uint8_t>& d) {
        be32(uint32_t(d.size())); std::vector<uint8_t> td(t, t + 4); td.insert(td.end(), d.begin(), d.end());
        std::fwrite(td.data(), 1, td.size(), fp); be32(crc32(td.data(), td.size()) ^ 0xFFFFFFFFu);
    };
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    std::fwrite(sig, 1, 8, fp);
    std::vector<uint8_t> ihdr = { uint8_t(w >> 24), uint8_t(w >> 16), uint8_t(w >> 8), uint8_t(w), uint8_t(h >> 24), uint8_t(h >> 16), uint8_t(h >> 8), uint8_t(h), 8, 2, 0, 0, 0 };
    chunk("IHDR", ihdr); chunk("IDAT", z); chunk("IEND", {});
    return std::fclose(fp) == 0;
}
// The disc render writes only into a private folder: it must hold a README.txt whose first line starts PRIVATE, and must not sit inside a
// git work tree (no .git in it or in any parent).
static bool private_out(const std::string& out, std::string& why)
{
    std::string d = out;
    for (char& ch : d) if (ch == '\\') ch = '/';
    while (d.size() > 1 && d.back() == '/') d.pop_back();
    FILE* r = std::fopen((d + "/README.txt").c_str(), "rb");
    if (!r) { why = d + "/README.txt missing (the private folder's marker)"; return false; }
    char first[64] = {}; const size_t n = std::fread(first, 1, sizeof first - 1, r); std::fclose(r);
    if (n < 7 || std::strncmp(first, "PRIVATE", 7) != 0) { why = d + "/README.txt does not start with PRIVATE"; return false; }
    for (std::string up = d;;) {
        FILE* g = std::fopen((up + "/.git/HEAD").c_str(), "rb");
        if (!g) g = std::fopen((up + "/.git").c_str(), "rb");
        if (g) { std::fclose(g); why = up + " is in a git work tree"; return false; }
        const size_t k = up.find_last_of('/');
        if (k == std::string::npos || k == 0 || (k == 2 && up[1] == ':')) break;
        up.resize(k);
    }
    return true;
}
static size_t after_bytes(const jpart::Art& a)   // the after-match art's pictures
{
    size_t n = a.font.atlas.px.size();
    for (const jpart::Image* i : { &a.cursor, &a.cursorline, &a.rule, &a.band, &a.carsol, &a.halftone, &a.swirl, &a.busy, &a.dots, &a.title_plate }) n += i->px.size();
    for (const jpart::Image& i : a.pl) n += i.px.size();
    for (const jpart::Image& i : a.win) n += i.px.size();
    for (const jpart::Image& i : a.guide) n += i.px.size();
    for (const jpart::Image& i : a.note) n += i.px.size();
    for (const jpart::Image& i : a.pad) n += i.px.size();
    return n;
}
static size_t peak_mb()   // the process's peak working set (Windows; 0 elsewhere)
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pm; pm.cb = sizeof pm;
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pm, sizeof pm)) return size_t(pm.PeakWorkingSetSize) >> 20;
#endif
    return 0;
}
static int render(const std::string& out, const char* jmf_path, const char* disc)
{
    std::string pwhy;
    if (disc && !private_out(out, pwhy)) { std::printf("refused: %s; game art is rendered only into the private review folder\n", pwhy.c_str()); return 2; }
    jpui::Jmf real; std::string why;
    const bool have = jmf_path && jpui::jmf_load(jmf_path, real, &why);
    if (jmf_path && !have) std::printf("menu font %s not read (%s): the synthetic font is used\n", jmf_path, why.c_str());
    const jpui::Jmf synth = synth_jmf();
    const jpui::Jmf& font = have ? real : synth;
    jponl::OnlineArt art = placeholder_art();
    jpart::Art after;
    if (disc) {   // the game's path: the disc copy's data folder and the loaders the port runs on its worker
        jpart::DirIo io(std::string(disc) + "/PS3_GAME/USRDIR/data/PS3");
        std::vector<std::string> log;
        art = jponl::load_online_art(io, log);
        after = jpart::load_art(io, log);
        for (const std::string& l : log) std::printf("log: %s\n", l.c_str());
        std::printf("online art %d of %d pieces; missing:", art.count(), int(jponl::N_PIECES));
        for (int p = 0; p < jponl::N_PIECES; p++) if (!art.has(p)) std::printf(" %s", jponl::piece_name(p));
        std::printf("\nafter-match art: font %s, cross %s, circle %s, busy %s\n", after.font.ok() ? "yes" : "NO", after.pad[jpart::PG_CROSS].ok() ? "yes" : "NO",
                    after.pad[jpart::PG_CIRCLE].ok() ? "yes" : "NO", after.busy.ok() ? "yes" : "NO");
        for (int p = 0; p < jponl::N_PIECES; p++) if (art.has(p)) std::printf("  %-22s %4dx%d\n", jponl::piece_name(p), art.im[p].w, art.im[p].h);
        std::printf("process peak after loading the art: %zu MB (the packages are read and freed group by group)\n", peak_mb());
    }
    if (have) { std::printf("menu font: %d glyphs from 0x%02X, cap %d, planes %d\n", real.count, real.first, real.cap, real.nst); test_margins(&real); }
    std::vector<std::pair<int, int>> sizes = { { 1920, 1080 }, { 2560, 1080 } };
    Canvas c; std::vector<uint8_t> rgba;
    const size_t art_mb = (art.bytes() + (disc ? after_bytes(after) : 0)) >> 20;
    for (auto sz : sizes) {
        jpui::BackdropOpts o; o.w = sz.first; o.h = sz.second;
        const jpui::Canvas bc = jpui::compose_backdrop(&art, o);
        jpui::BackdropPage page; page.w = bc.w; page.h = bc.h; jpui::to_rgba(bc, page.pic);
        for (const auto& sv : screens(sz.first, sz.second)) {
            if (!disc && sz.first == 2560 && sv.first != "hub_play") continue;
            c.make(sz.first, sz.second);   // one canvas for every repaint, as the game's worker keeps it
            PaintCache pc; Res r; r.jmf = &font; r.online = &art; r.page = &page; if (disc) r.art = &after;
            Painter P(c, r, pc);
            const auto t0 = std::chrono::steady_clock::now();
            P.paint(sv.second);
            const Rect b = busy_rect(sv.second, c.w, c.h);
            if (b.w) { Canvas bz; bz.make(b.w, b.h); paint_busy(bz, 2, disc ? &after : nullptr); jpui::blit(c, bz, b.x, b.y); }
            const double ms = jpui::ms_since(t0);
            c.straight(rgba);
            const std::string fn = out + "/" + sv.first + (sz.first == 2560 ? "_21x9" : "") + ".png";
            std::printf("%s  %dx%d  painted in %.0f ms%s\n", fn.c_str(), c.w, c.h, ms, write_png(fn, c.w, c.h, rgba) ? "" : "  (NOT WRITTEN)");
        }
        if (sz.first == 1920)
            std::printf("memory after the 1920x1080 screens: art %zu MB decoded, canvas %zu MB, picture %zu MB, backdrop page %zu MB; process peak %zu MB\n", art_mb,
                        (c.c.capacity() * sizeof(float)) >> 20, rgba.capacity() >> 20, page.pic.capacity() >> 20, peak_mb());
    }
    std::printf("process peak working set: %zu MB\n", peak_mb());
    return 0;
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc >= 3 && !std::strcmp(argv[1], "--render")) {
        const char* jmf = nullptr; const char* disc = nullptr;
        for (int i = 3; i < argc; i += 2) {
            if (i + 1 < argc && !std::strcmp(argv[i], "--jmf")) jmf = argv[i + 1];
            else if (i + 1 < argc && !std::strcmp(argv[i], "--disc")) disc = argv[i + 1];
            else { std::printf("unknown option %s\n", argv[i]); return 2; }
        }
        return render(argv[2], jmf, disc);
    }
    test_layout(); test_margins(nullptr); test_flow_hub(); test_flow_quick(); test_flow_rooms(); test_flow_code(); test_settings(); test_discord_row(); test_room_mode(); test_gate(); test_review_flow(); test_misc(); test_paint();
    if (fails) { std::printf("online_menu_test: %d FAILED\n", fails); return 1; }
    std::printf("online_menu_test: all passed\n");
    return 0;
}
