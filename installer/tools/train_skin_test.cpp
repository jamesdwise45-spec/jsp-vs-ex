// Host test of the Training menu's game-art painter (installer/port/jsp/jsp_train_skin.h): the 16-bit texture decode, mirror / turn, the
// star-slot finder, the menu model (same rows as before; no Ghost category without ghost rows; the GHOST EXTENSION POINT), the "usable" gate
// (no drawn stand-in: a missing piece means the game's own pause menu), the three paints inside their pictures, the word wrap, the row label
// and its DXT5 encoding (round trip through jsp_pick_art.h's decoder), the ASCII fold, and the paint time (printed). Synthetic data only.
//
// Desk use (NOT in CI; needs the player's own disc folder; writes only the previews asked for, to a PRIVATE folder - never commit them):
//   train_skin_test --data <disc>/PS3_GAME/USRDIR/data/PS3 --preview DIR [--bg fight.ppm]
#include "../port/jsp/jsp_train_skin.h"
#include "../port/jsp/jsp_ghost_gt.h"   // the GT1 explainer text (desk preview)

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using jpart::Bytes;
using jpart::Image;

static Image solid(int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    Image im; im.w = w; im.h = h; im.px.resize(size_t(w) * h * 4);
    for (size_t i = 0; i < im.px.size(); i += 4) { im.px[i] = r; im.px[i + 1] = g; im.px[i + 2] = b; im.px[i + 3] = a; }
    return im;
}
// a synthetic SpFt font: every printable char a 10 x 16 block (cap 16), line 24, base 20
static jpart::Font font()
{
    Bytes s(0x40, 0); std::memcpy(s.data(), "SpFt", 4);
    const uint32_t gt = 0x40 + 16, bm = 0x40;
    auto w32 = [&s](size_t at, uint32_t v) { s[at] = uint8_t(v >> 24); s[at + 1] = uint8_t(v >> 16); s[at + 2] = uint8_t(v >> 8); s[at + 3] = uint8_t(v); };
    w32(0x14, 95); w32(0x18, gt); w32(0x1C, bm); s[0x24] = 24; s[0x26] = 20;
    s.resize(gt + 95 * 8, 0);
    w32(bm, 0); w32(bm + 4, 0xFFFFFFFFu); w32(bm + 8, 0xFFFFFFFFu); w32(bm + 12, 0x7FFFFFFFu);
    for (int i = 0; i < 95; i++) {
        uint8_t* e = &s[gt + size_t(i) * 8];
        const uint32_t pk = uint32_t(12 * i);
        e[0] = 10; e[1] = uint8_t(pk >> 16); e[2] = uint8_t(pk >> 8); e[3] = uint8_t(pk); e[4] = 16; e[5] = 1; e[6] = 1; e[7] = 4;
    }
    Image tex = solid(1200, 16, 255, 255, 255, 255);
    jpart::Font f;
    CHECK(jpart::spft_parse(s, tex, f));
    return f;
}
static jpart::Art art()
{
    jpart::Art a;
    for (auto& p : a.pl) p = solid(64, 64, 20, 20, 20, 220);
    a.cursor = solid(256, 64, 255, 180, 0, 255); a.cursorline = solid(64, 32, 255, 220, 80, 255);
    a.rule = solid(256, 8, 255, 255, 255, 200); a.band = solid(256, 64, 255, 255, 255, 60);
    for (auto& g : a.guide) g = solid(32, 39, 196, 196, 196, 255);
    for (auto& p : a.pad) p = solid(64, 64, 80, 80, 255, 255);
    for (auto& n : a.note) n = solid(64, 228, 30, 30, 30, 230);
    a.font = font();
    a.words["BUT_000"] = "Confirm";
    return a;
}
static Image star_row()   // five 20 x 24 stars, 4 px apart, starting at x 2
{
    Image im = solid(118, 24, 0, 0, 0, 0);
    for (int k = 0; k < 5; k++) for (int y = 0; y < 24; y++) for (int x = 2 + 24 * k; x < 22 + 24 * k; x++) im.px[(size_t(y) * im.w + x) * 4 + 3] = 255;
    return im;
}
static jptskin::Set set(const jpart::Art& a)
{
    jptskin::Set S; S.art = &a;
    Image arrow = solid(18, 21, 255, 230, 0, 255);
    arrow.px[3] = 0;   // one marked corner (top left transparent) to follow the mirror / turns
    jptskin::extra_from(S.extra, solid(32, 32, 255, 200, 0, 255), star_row(), arrow);
    S.extra.btn_select = solid(128, 64, 200, 200, 200, 255); S.extra.btn_triangle = solid(64, 64, 0, 200, 0, 255);
    S.extra.btn_square = solid(64, 64, 200, 0, 200, 255); S.extra.btn_r1 = solid(64, 64, 100, 100, 100, 255);
    S.words["PAU_003"] = "Skill table"; S.words["PAU_009"] = "Re-select character(s)"; S.words["PAU_010"] = "Return to main menu";
    return S;
}

static void test_decode()
{
    const uint8_t d[4] = { 0xF8, 0x40, 0x0F, 0xFF };   // A F R 8 G 4 B 0 ; A 0 R F G F B F
    const Image im = jptskin::decode_argb4444(d, 4, 2, 1);
    CHECK(im.ok() && im.px[0] == 0x88 && im.px[1] == 0x44 && im.px[2] == 0 && im.px[3] == 255);
    CHECK(im.px[4] == 255 && im.px[5] == 255 && im.px[6] == 255 && im.px[7] == 0);
    CHECK(!jptskin::decode_argb4444(d, 3, 2, 1).ok());           // short data
    CHECK(!jptskin::decode_argb4444(d, 4, 0, 1).ok());           // no size
    CHECK(!jptskin::decode_argb4444(d, 4, 5000, 1).ok());        // over the cap
}
static void test_turns()
{
    Image s = solid(3, 2, 0, 0, 0, 255); s.px[3] = 0;   // (0, 0) transparent
    const Image m = jptskin::mirror_x(s);
    CHECK(m.w == 3 && m.h == 2 && m.px[(2) * 4 + 3] == 0 && m.px[3] == 255);
    const Image cw = jptskin::turn(s, true), ccw = jptskin::turn(s, false);
    CHECK(cw.w == 2 && cw.h == 3 && ccw.w == 2 && ccw.h == 3);
    CHECK(cw.px[(0 * 2 + 1) * 4 + 3] == 0);    // clockwise: top left -> top right
    CHECK(ccw.px[(2 * 2 + 0) * 4 + 3] == 0);   // anticlockwise: top left -> bottom left
    CHECK(!jptskin::turn(Image(), true).ok());
}
static void test_slots()
{
    const std::vector<float> c = jptskin::slot_centres(star_row());
    CHECK(c.size() == 5);
    if (c.size() == 5) { CHECK(std::fabs(c[0] - 12.0f) < 0.6f); CHECK(std::fabs(c[4] - 108.0f) < 0.6f); }
    Image four = star_row(); for (int y = 0; y < 24; y++) for (int x = 98; x < 118; x++) four.px[(size_t(y) * 118 + x) * 4 + 3] = 0;
    CHECK(jptskin::slot_centres(four).empty());   // not five stars: not used
}
static std::vector<std::string> names(const std::vector<jptskin::Cat>& v) { std::vector<std::string> n; for (auto& c : v) n.push_back(c.name); return n; }
static void test_model()
{
    using namespace jptskin;
    Flags f; f.opts = true; f.groupcam = true;
    const std::vector<Cat> m = build_model(f);
    // the same categories, rows, order and game rows as the menu before the re-skin (feat_training_menu.cpp at 26eb8d9)
    const std::vector<std::string> want = { "CPU Settings", "System Settings", "Position Reset", "Camera / HUD", "Skill table", "Re-select character(s)", "Return to main menu" };
    CHECK(names(m) == want);
    CHECK(m[0].opts.size() == 2 && m[0].opts[0].kind == K_STARS && m[0].opts[1].kind == K_BEHAVIOR);
    CHECK(m[1].opts.size() == 3 && m[1].opts[1].id == V_COOLDOWN && m[1].opts[2].id == V_BURST);
    CHECK(m[1].opts[1].label == "Infinite Support" && m[1].opts[1].kind == K_ONOFF);   // FIX (test15 report): On = no cooldown (was "Support Cooldown", Off = none)
    CHECK(m[2].opts.size() == 5 && m[2].opts[4].id == V_RESET_SAVED);
    CHECK(m[3].opts.size() == 3 && m[3].opts[1].id == V_GROUPCAM && m[3].opts[2].id == V_HIDEHUD);
    CHECK(m[4].game_row == 2 && m[5].game_row == 4 && m[6].game_row == 5 && m[4].opts.empty());
    for (const Cat& c : m) CHECK(c.name != "Ghost");   // no ghost rows: no Ghost category
    // TRAIN_OPTS=0 and no Group Camera
    Flags g; g.opts = false;
    const std::vector<Cat> m2 = build_model(g);
    CHECK(names(m2) == std::vector<std::string>({ "System Settings", "Camera / HUD", "Skill table", "Re-select character(s)", "Return to main menu" }));
    CHECK(m2[0].opts.size() == 1 && m2[1].opts.size() == 2);
    // GHOST EXTENSION POINT: three rows from the GT0 hooks -> a Ghost category right after the CPU's
    Flags h = f; h.ghost_rows = 3; h.ghost_labels = { "Ghost", "Level" }; h.ghost_help = { "Which ghost." };
    const std::vector<Cat> m3 = build_model(h);
    CHECK(m3.size() == m.size() + 1 && m3[1].name == "Ghost" && m3[1].opts.size() == 3 && m3[1].game_row == 0);
    CHECK(m3[1].opts[0].kind == K_GHOST && m3[1].opts[2].id == V_GHOST0 + 2 && m3[1].opts[1].label == "Level" && m3[1].opts[2].label == "Ghost");
    CHECK(m3[1].opts[0].help == "Which ghost." && m3[1].opts[1].help.empty());
    // GT0: a ghost match is a standard match: ghost rows in three categories, no practice settings, the game's Restart (row 3) is back
    Flags gm = f; gm.ghost_rows = 5; gm.ghost_match = true; gm.ghost_cat = { 0, 0, 1, 1, 2 }; gm.ghost_cat_names = { "Ghost", "What would they do?", "This Match" };
    const std::vector<Cat> m4 = build_model(gm);
    CHECK(names(m4) == std::vector<std::string>({ "Ghost", "What would they do?", "This Match", "Camera / HUD", "Skill table", "Restart", "Re-select character(s)", "Return to main menu" }));
    CHECK(m4[0].opts.size() == 2 && m4[1].opts.size() == 2 && m4[2].opts.size() == 1 && m4[2].opts[0].id == V_GHOST0 + 4);
    CHECK(m4[3].opts.size() == 1 && m4[3].opts[0].id == V_HIDEHUD && m4[5].game_row == 3);
    for (const Cat& c : m4) for (const Opt& o : c.opts) CHECK(o.id != V_STAMINA && o.id != V_BURST && o.id != V_COOLDOWN && o.id != V_FREECAM && o.id != V_STARS && o.kind != K_ACTION);
    // the game's own names when the set has them
    jpart::Art a = art(); Set S = set(a); S.words["PAU_003"] = "Tabla";
    CHECK(build_model(f, &S)[4].name == "Tabla");
}
static void test_usable()
{
    jpart::Art a = art();
    jptskin::Set S = set(a);
    CHECK(S.usable());
    jptskin::Set n; CHECK(!n.usable());
    { jpart::Art b = art(); b.pl[4] = Image(); jptskin::Set T = set(b); CHECK(!T.usable()); }
    { jpart::Art b = art(); b.band = Image(); jptskin::Set T = set(b); CHECK(!T.usable()); }
    { jpart::Art b = art(); b.pad[jpart::PG_LEFT] = Image(); jptskin::Set T = set(b); CHECK(!T.usable()); }
    { jpart::Art b = art(); b.font = jpart::Font(); jptskin::Set T = set(b); CHECK(!T.usable()); }
    { jptskin::Set T = set(a); T.extra.slot.clear(); CHECK(!T.usable()); }
    { jptskin::Set T = set(a); T.extra.arrow_up = Image(); CHECK(!T.usable()); }
    CHECK(S.word("BUT_000", "x") == "Confirm" && S.word("PAU_010", "x") == "Return to main menu" && S.word("NOPE", "x") == "x");
}
static jptskin::View view(const jptskin::Set& S, int cat, int focus, int sel)
{
    using namespace jptskin;
    Flags f; f.groupcam = true;
    const std::vector<Cat> m = build_model(f, &S);
    View v; v.cat = cat; v.focus = focus; v.sel = sel;
    for (const Cat& c : m) { v.cats.push_back(c.name); v.cat_game.push_back(c.game_row ? 1 : 0); }
    const Cat& c = m[size_t(cat)];
    v.rtitle = c.name; v.about = c.about;
    for (const Opt& o : c.opts) {
        Row r; r.label = o.label; r.kind = o.kind;
        if (o.kind == K_STARS) r.stars = 3; else if (o.kind == K_BEHAVIOR) { r.value = "Fights"; r.locked = true; } else if (o.kind == K_ONOFF) r.value = "On";
        else if (o.id == V_RESET_SAVED) { r.value = "Nothing saved"; r.dim_value = true; }
        v.rows.push_back(r);
    }
    if (focus == 1 && !c.opts.empty()) v.help = c.opts[size_t(sel)].help;
    v.guide = { { jpart::PG_CROSS, -1, "Confirm" }, { jpart::PG_CIRCLE, -1, "Close menu" } };
    return v;
}
static bool inside(const jptskin::Pic& p) { return p.x >= 0 && p.y >= 0 && p.x + p.w <= 1280 && p.y + p.h <= 720 && p.px.size() == size_t(p.w) * p.h * 4; }
static int opaque(const jptskin::Pic& p, int x0, int y0, int x1, int y1)
{
    int n = 0;
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) n += p.px[(size_t(y) * p.w + x) * 4 + 3] > 0;
    return n;
}
static void test_paint()
{
    jpart::Art a = art(); jptskin::Set S = set(a);
    for (int cat = 0; cat < 7; cat++) for (int focus = 0; focus < 2; focus++) {
        const jptskin::View v = view(S, cat, focus, 0);
        const jptskin::Pic l = jptskin::paint_left(S, v), r = jptskin::paint_right(S, v), g = jptskin::paint_guide(S, v);
        CHECK(inside(l) && inside(r) && inside(g));
        CHECK(l.x + l.w <= r.x);   // the two windows do not overlap
        CHECK(opaque(l, 0, 0, l.w, l.h) == l.w * l.h);   // the panel covers its window (the synthetic panel is opaque-ish everywhere)
    }
    // the dimmed window is darker than the one in use (the game's panel tinted)
    const jptskin::View v0 = view(S, 0, 0, 0), v1 = view(S, 0, 1, 0);
    const jptskin::Pic l0 = jptskin::paint_left(S, v0), l1 = jptskin::paint_left(S, v1);
    long s0 = 0, s1 = 0; for (size_t i = 0; i < l0.px.size(); i += 4) { s0 += l0.px[i]; s1 += l1.px[i]; }
    CHECK(s1 < s0);
    // keys follow the state
    jptskin::View k = v1; const std::string kr = k.key_right(); k.sel = 1; CHECK(k.key_right() != kr);
    k = v1; k.rows[0].stars = 4; CHECK(k.key_right() != kr);
    k = v0; const std::string kl = k.key_left(); k.cat = 2; CHECK(k.key_left() != kl);
    // scrolling: Position Reset has 5 rows (no scroll); 9 rows scroll and draw only kRightRows
    jptskin::View many = view(S, 2, 1, 0);
    for (int i = 0; i < 4; i++) many.rows.push_back(many.rows[0]);
    many.scroll = 2; many.sel = 8;
    const jptskin::Pic rm = jptskin::paint_right(S, many);
    CHECK(inside(rm));
    // a game row: its line and the game's Cross + "Confirm"
    const jptskin::Pic rg = jptskin::paint_right(S, view(S, 4, 0, 0));
    CHECK(inside(rg) && opaque(rg, 0, 0, rg.w, rg.h) > 0);
    // timing (printed): the slowest page
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 5; i++) { (void)jptskin::paint_left(S, v1); (void)jptskin::paint_right(S, view(S, 2, 1, 1)); }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 5.0;
    std::printf("paint left + right: %.1f ms\n", ms);
}
static void test_wrap()
{
    jpart::Art a = art(); const jpskin::Painter P(&a, nullptr);
    const auto w = jptskin::wrap(P, "aaaa bbbb cccc dddd", 50.0f, 1.0f, 2);   // 12 px a char: "aaaa" = 48
    CHECK(w.size() == 2 && w[0] == "aaaa");
    for (const std::string& l : w) CHECK(P.tw(l, 1.0f) <= 50.0f);
    CHECK(jptskin::wrap(P, "", 50.0f, 1.0f, 2).empty());
    CHECK(jptskin::wrap(P, "ab cd", 500.0f, 1.0f, 2).size() == 1);
}
static void test_fight()
{
    jpart::Art a = art(); jptskin::Set S = set(a);
    CHECK(jptskin::fight_ok(S) && jptskin::keys_ok(S));
    { jptskin::Set T = set(a); T.extra.btn_r1 = Image(); CHECK(!jptskin::keys_ok(T)); }
    { jpart::Art b = art(); b.note[1] = Image(); jptskin::Set T = set(b); CHECK(!jptskin::fight_ok(T)); }
    const jptskin::Pic k = jptskin::paint_keyline(S), t = jptskin::paint_toast(S, "Positions saved"), r = jptskin::paint_readout(S, "Damage 120 | Combo 3", "P1 HP 4000/4000");
    CHECK(inside(k) && inside(t) && inside(r));
    CHECK(k.y + k.h <= 720 && std::abs((k.x + k.w / 2) - 640) <= 1);   // centred at the foot
    CHECK(r.x + r.w == jptskin::kReadRight && r.y == jptskin::kReadY);  // the readout keeps its place at the top right
    CHECK(opaque(r, 0, 0, r.w, r.h) == r.w * r.h);                      // inside the game panel
    const jptskin::Pic r2 = jptskin::paint_readout(S, "Damage 120 | Combo 3 | a much longer line", "x");
    CHECK(r2.w > r.w && r2.x + r2.w == jptskin::kReadRight);            // grows to the left
}
static void test_styles()
{
    const jpart::Font f = font();
    using jptskin::styled_rgba;
    const std::vector<uint8_t> ti = styled_rgba(f, "Battle Modes", jptskin::TITLE), mk = styled_rgba(f, "Battle Modes", jptskin::MARK);
    CHECK(ti.size() == size_t(512) * 64 * 4 && mk.size() == size_t(1024) * 128 * 4);
    int orange = 0, rimdark = 0; for (size_t i = 0; i < ti.size(); i += 4) if (ti[i + 3] > 200) { if (ti[i] > 180 && ti[i + 2] < 60) orange++; if (ti[i] < 110 && ti[i + 1] < 60) rimdark++; }
    CHECK(orange > 300 && rimdark > 100);
    int amax = 0, xmax = 0, xmin = 1024; for (int y = 0; y < 128; y++) for (int x = 0; x < 1024; x++) { const int al = mk[(size_t(y) * 1024 + x) * 4 + 3]; if (al) { amax = std::max(amax, al); xmax = std::max(xmax, x); xmin = std::min(xmin, x); } }
    CHECK(amax > 20 && amax <= 27 && xmax <= 1006 && xmax >= 990 && xmin > 400);   // faint, right-aligned at x ~1003
    CHECK(jptskin::dxt5_encode(ti, 512, 64).size() == 32768u && jptskin::dxt5_encode(mk, 1024, 128).size() == 131072u);   // the former pictures' sizes
}
static void test_label()
{
    CHECK(jptskin::ascii_fold("Mode entra\xC3\xAEnement") == "Mode entrainement");
    CHECK(jptskin::ascii_fold("Modalit\xC3\xA0 allenamento") == "Modalita allenamento");
    CHECK(jptskin::ascii_fold("x\xE2\x80\x94y") == "x?y");
    CHECK(jptskin::ascii_fold("Training Mode") == "Training Mode");
    const jpart::Font f = font();
    for (int dark = 0; dark < 2; dark++) {
        const std::vector<uint8_t> px = jptskin::label_rgba(f, "Training Mode", dark != 0);
        CHECK(px.size() == size_t(300) * 43 * 4);
        int core = 0, rim = 0, right = 0;
        for (int y = 0; y < 43; y++) for (int x = 0; x < 300; x++) {
            const uint8_t* p = &px[(size_t(y) * 300 + x) * 4];
            if (p[3] > 200 && (dark ? p[0] < 40 : p[0] > 180)) core++;
            if (p[3] > 200 && (dark ? p[0] > 200 : p[0] < 40)) rim++;
            if (p[3] > 0 && x >= 290) right++;
        }
        CHECK(core > 500 && rim > 200 && right == 0);   // letters, their rim / glow, and nothing cut at the right edge
        const std::vector<uint8_t> bc = jptskin::dxt5_encode(px, 300, 43);
        CHECK(bc.size() == 13200u);   // the size of the game's row-label texture
        const Image back = jpart::decode_dxt(bc.data(), bc.size(), 300, 43, true);
        CHECK(back.ok());
        double ea = 0, ec = 0; int n = 0;
        for (size_t i = 0; i < px.size(); i += 4) { ea += std::abs(int(back.px[i + 3]) - px[i + 3]); if (px[i + 3] > 128) { ec += std::abs(int(back.px[i]) - px[i]); n++; } }
        ea /= double(px.size() / 4); ec /= std::max(n, 1);
        std::printf("label %s: DXT5 mean error alpha %.2f, grey %.2f\n", dark ? "dark" : "light", ea, ec);
        CHECK(ea < 6.0 && ec < 24.0);
    }
    // a long text is fitted, never cut
    const std::vector<uint8_t> lp = jptskin::label_rgba(f, "A very long label that does not fit", false);
    int right = 0; for (int y = 0; y < 43; y++) for (int x = 292; x < 300; x++) right += lp[(size_t(y) * 300 + x) * 4 + 3] > 0;
    CHECK(right == 0);
    CHECK(jptskin::label_rgba(jpart::Font(), "x", false) == std::vector<uint8_t>(size_t(300) * 43 * 4, 0));   // no font: empty
    // a flat block encodes and decodes exactly
    std::vector<uint8_t> flat(size_t(8) * 4 * 4, 0); for (size_t i = 0; i < flat.size(); i += 4) { flat[i] = flat[i + 1] = flat[i + 2] = 255; flat[i + 3] = 255; }
    const Image fb = jpart::decode_dxt(jptskin::dxt5_encode(flat, 8, 4).data(), 32, 8, 4, true);
    CHECK(fb.ok() && fb.px[0] == 255 && fb.px[3] == 255);
}


// FIX (gt0 g4): a re-show soon after a blink keeps the focus window; a real leave (the menu asked the game for a row) or a late re-show does not
static void test_resume()
{
    jptskin::Resume r;
    CHECK(r.show(100) == 0);                       // nothing kept: the left window
    r.lost(1000, false, 1, 3000); CHECK(r.show(2500) == 1);   // a blink, back within the keep time: the right window again
    CHECK(r.show(2600) == 0);                      // used once
    r.lost(1000, false, 1, 3000); CHECK(r.show(4001) == 0);   // too late: a new pause
    r.lost(1000, true, 1, 3000); CHECK(r.show(1100) == 0);    // the menu asked the game for a row: a real leave
    r.lost(1000, false, 0, 3000); CHECK(r.show(1100) == 0);   // the left window was in use: stays left
}

// FIX (gt0 run g15): the after-match list (after a decided round, no fight HUD) gets no pause skin; a pause in a running round does
static void test_after_match()
{
    jptskin::AfterMatch m;
    CHECK(!m.list(false) && !m.list(true));        // nothing decided: every list is the pause list
    m.tick(0, true); CHECK(!m.list(false));        // a round running, then its pause (the HUD may be away while paused)
    m.tick(-1, false); CHECK(!m.list(false));      // no result object: no change
    m.tick(1, true); CHECK(!m.list(true));         // decided, the HUD still up (the Results): not the list yet
    m.tick(1, false); CHECK(m.list(false));        // the after-match list: no pause skin
    m.tick(-1, false); CHECK(m.list(false));       // the result object gone: still the after-match list
    m.tick(3, false); CHECK(m.list(false));        // time up counts as decided
    m.tick(0, false); CHECK(m.list(false));        // a reset result without a fight is not a new round yet
    m.tick(0, true); CHECK(!m.list(false));        // Rematch: the new round runs, its pause gets the skin again
}

// STYLE A (lane menu-a): the gate (frame pieces + faces + the old pieces), every picture inside the screen, and the fallback: with no
// cut-out face (disc art failed) every list row still shows its words in SpFt (the art review found blank rows otherwise)
static void test_style_a()
{
    jpart::Art a = art();
    jptskin::Set S; S.art = &a;
    S.extra.star_on = solid(20, 24, 255, 220, 0, 255); S.extra.star_row = star_row(); S.extra.slot = jptskin::slot_centres(S.extra.star_row);
    const Image ar = solid(12, 20, 255, 255, 0, 255); jptskin::extra_from(S.extra, S.extra.star_on, S.extra.star_row, ar);
    CHECK(S.usable() && !S.style_a());
    jpart::MenuA m;
    m.comic_up[0] = solid(64, 64, 200, 0, 0, 255); m.comic_dn[0] = solid(64, 63, 200, 0, 0, 255); m.title_bar = solid(64, 92, 30, 30, 30, 230);
    m.sweep = solid(64, 42, 250, 200, 0, 255); m.help_pl = solid(64, 112, 20, 20, 20, 240); m.gold_line = solid(64, 16, 255, 200, 0, 255);
    S.menu = &m; CHECK(!S.style_a());   // no faces object: the old look
    const jlface::Faces none; S.faces = &none; CHECK(S.style_a());
    jptskin::View v = view(S, 0, 0, 0); v.help = "A help line"; v.comic = 5; v.gold = "Ghost";
    CHECK(jptskin::right_rows(S) == jptskin::kARows);
    const std::vector<jptskin::Pic> back = jptskin::paint_back_a(S, v);
    const jptskin::Pic l = jptskin::paint_list_a(S, v), r = jptskin::paint_panel_a(S, v), h = jptskin::paint_help_a(S, v.help);
    for (const auto& p : back) CHECK(inside(p));
    CHECK(inside(l) && inside(r) && inside(h));
    for (int i = 0; i < int(v.cats.size()); i++) {   // each row: SpFt words where the face would be (white, or black on the sweep)
        const int y = int(jptskin::a_row_y(v, i)) - l.y, x0 = jptskin::kAListX + i * jptskin::kAStep + 18;
        int ink = 0;
        for (int yy = y + 33 - 16; yy < y + 33; yy++) for (int xx = x0; xx < x0 + 60; xx++) {
            const uint8_t* p = &l.px[(size_t(yy) * l.w + xx) * 4];
            ink += i == v.cat ? (p[3] > 200 && p[0] < 60) : (p[3] > 100 && p[0] > 200 && p[1] > 200 && p[2] > 200);
        }
        CHECK(ink > 30);
    }
    // the missing comic colour falls back to the red one; the help bar spans the screen
    CHECK(back.size() == 2 && back[0].w == 1280 && h.w == 1280 && h.y + h.h <= 720);
}

// the pause panel's hide test: inside = 1; the dark strip (x 445-835, y 485-500 at 720p, its quad wider than the panel) = 2 with the wide
// rule only; a tall or full-screen draw and anything centred outside stay drawn
static void test_hide()
{
    auto ndc = [](float x0, float y0, float x1, float y1) { return std::vector<float>{ x0 / 640.0f - 1, 1 - y1 / 360.0f, x1 / 640.0f - 1, 1 - y0 / 360.0f }; };
    CHECK(jptskin::pause_hide(ndc(450, 200, 830, 520).data(), true) == 1);
    const std::vector<float> strip = ndc(300, 485, 980, 500);   // the strip's quad, wider than the panel's place
    CHECK(jptskin::pause_hide(strip.data(), false) == 0 && jptskin::pause_hide(strip.data(), true) == 2);
    CHECK(jptskin::pause_hide(ndc(0, 0, 1280, 720).data(), true) == 0);       // the full-screen copy
    { const float l[4] = { 0.000f, -0.531f, 0.306f, -0.353f }, r[4] = { -0.306f, -0.531f, 0.000f, -0.353f };   // the strip as the in-game log saw it
      CHECK(jptskin::pause_hide(l, true) == 2 && jptskin::pause_hide(r, true) == 2 && jptskin::pause_hide(l, false) == 0); }
    CHECK(jptskin::pause_hide(ndc(300, 200, 980, 500).data(), true) == 0);    // tall
    CHECK(jptskin::pause_hide(ndc(20, 600, 300, 640).data(), true) == 0);     // the player block, bottom left
    CHECK(jptskin::share_pct("Dash in 46%") == 46 && jptskin::share_pct("100%") == 100 && jptskin::share_pct("Off") == -1 && jptskin::share_pct("%") == -1);
}

// ---- lane 5b: the Ghost Workshop's pieces (GHOST WORKSHOP block) --------------------------------------------------------------------------
// Synthetic Style A art shaped like the game's (a chevron per level, the volume bar, the flame, the arrow), the pieces at their used sizes,
// strings up to 90 letters never spilling out of their place, the suggested-step mark visible at every step -3..+3, the motion pure and
// deterministic at fixed times. With JSP_SHOTS=<folder> it also writes PNG renders there (private; never commit them).
namespace ws5b {
using namespace jptskin;
static Image chevron(int lvl)   // a ">" 24 x 32, yellow (lvl 1) to red (lvl 8), with a dark rim
{
    Image im = solid(24, 32, 0, 0, 0, 0);
    const float t = (lvl - 1) / 7.0f;
    for (int y = 0; y < 32; y++) for (int x = 0; x < 24; x++) {
        const float cy = std::fabs(y + 0.5f - 16.0f), cx = x + 0.5f;
        const float d = std::fabs(cx - (24 - (4 + cy * 0.9f) - 6));   // a slanted stroke on each half: ">" (tip at the right, mid-height)
        if (d > 7 || cy > 15) continue;
        uint8_t* p = &im.px[(size_t(y) * 24 + x) * 4];
        const bool rim = d > 5 || cy > 13.5f;
        p[0] = rim ? 60 : 255; p[1] = rim ? 20 : uint8_t(230 - 200 * t); p[2] = rim ? 0 : uint8_t(40 - 40 * t); p[3] = 255;
    }
    return im;
}
static Image blob(int w, int h, uint8_t r, uint8_t g, uint8_t b)   // an additive glow: bright centre, black edge
{
    Image im = solid(w, h, 0, 0, 0, 255);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const float dx = (x + 0.5f) / w * 2 - 1, dy = (y + 0.5f) / h * 2 - 1, k = std::max(0.0f, 1 - std::sqrt(dx * dx + dy * dy));
        uint8_t* p = &im.px[(size_t(y) * w + x) * 4]; p[0] = uint8_t(r * k); p[1] = uint8_t(g * k); p[2] = uint8_t(b * k);
    }
    return im;
}
static Image hbar(int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    Image im = solid(w, h, r, g, b, a);
    for (int x = 0; x < w; x++) { im.px[size_t(x) * 4 + 3] = a / 2; im.px[(size_t(h - 1) * w + x) * 4 + 3] = a / 2; }
    return im;
}
struct Kit {
    jpart::Art a; jpart::MenuA m; jlface::Faces f; Set S;
    Kit()
    {
        a = art();
        S = set(a);
        m.comic_up[0] = solid(64, 64, 200, 0, 0, 255); m.comic_dn[0] = solid(64, 63, 200, 0, 0, 255);
        m.comic_up[5] = solid(64, 64, 120, 40, 170, 255); m.comic_dn[5] = solid(64, 63, 120, 40, 170, 255);
        m.title_bar = solid(64, 92, 30, 30, 30, 230); m.sweep = hbar(64, 42, 250, 200, 0, 255); m.help_pl = solid(64, 112, 20, 20, 20, 240);
        m.gold_line = solid(64, 16, 255, 200, 0, 255); m.fire = blob(64, 48, 255, 140, 20); m.deco = solid(64, 64, 200, 160, 40, 120);
        m.yaz = solid(20, 28, 255, 230, 0, 255); m.grade0 = hbar(128, 16, 60, 60, 60, 220); m.grade1 = hbar(128, 16, 255, 190, 30, 255);
        m.locked = solid(29, 32, 180, 180, 180, 255);
        for (int i = 1; i <= 8; i++) m.level[i] = chevron(i);
        a.cursorline = blob(64, 32, 255, 220, 80);
        S.menu = &m; S.faces = &f;
    }
};
static WsView simple_view(int sel)
{
    WsView v;
    v.name = "Kurosaki"; v.tags = "Rushdown, Guards a lot"; v.level_word = "Normal"; v.level = 2; v.still = 0.86;
    v.cats = { "Simple", "Suggested" }; v.cat = 0; v.focus = 1;
    v.rtitle = "Simple";
    auto row = [](const char* l, const char* val, int kind, int type) { WsRow r; r.label = l; r.value = val; r.kind = kind; r.type = type; return r; };
    v.rows = { row("Style", "Defensive", 0, 0), row("Aggression", "+1  (Suggested +2)", 0, 1), row("Defence", "+2  Suggested", 0, 1), row("Combos", "0", 0, 1),
               row("Original play", "86%  min 60%", 2, 2), row("Your ghost here", "Mid, you attack", 0, 3), row("Use suggested", "Apply 2", 1, 4), row("Reset to suggested", "Select", 1, 5) };
    v.rows[1].step = 1; v.rows[1].sugg_step = 2; v.rows[1].sugg = true;
    v.rows[2].step = 2; v.rows[2].sugg_step = 2; v.rows[2].sugg = true;
    v.rows[3].step = 0;
    v.rows[4].meter = 0.86;
    if (sel >= 0 && sel < int(v.rows.size())) v.rows[size_t(sel)].sel = true;
    v.show_bars = true; v.bars.ok = true; v.bars.situation = "Mid range, you are attacking"; v.bars.n = 3;
    v.bars.words[0] = "Guard 0.8s"; v.bars.words[1] = "Dash in"; v.bars.words[2] = "Light x2";
    v.bars.plain[0] = 0.14; v.bars.edited[0] = 0.27; v.bars.plain[1] = 0.22; v.bars.edited[1] = 0.18; v.bars.plain[2] = 0.18; v.bars.edited[2] = 0.16;
    v.help = "More attacks and dashes in, fewer waits. Only moves you really used.";
    return v;
}
static bool on_screen(const WsRect& r) { return r.w > 0 && r.h > 0 && r.x >= 0 && r.y >= 0 && r.x + r.w <= 1280 && r.y + r.h <= 720; }
static bool within(const WsRect& a, const WsRect& b) { return a.x >= b.x && a.y >= b.y && a.x + a.w <= b.x + b.w && a.y + a.h <= b.y + b.h; }
static bool overlap(const WsRect& a, const WsRect& b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }
// a full-screen RGBA frame (straight colour over a checker), the caller's blits
struct Frame {
    std::vector<float> c = std::vector<float>(size_t(1280) * 720 * 3);
    Frame() { for (int y = 0; y < 720; y++) for (int x = 0; x < 1280; x++) { const float v = ((x / 16 + y / 16) & 1) ? 58.0f : 84.0f; float* o = &c[(size_t(y) * 1280 + x) * 3]; o[0] = v; o[1] = v * 0.9f; o[2] = v * 1.1f; } }
    void blit(const Pic& q, int X0, int Y0, int cut_w = -1)
    {
        const int w = cut_w < 0 ? q.w : std::min(q.w, cut_w);
        for (int y = 0; y < q.h; y++) for (int x = 0; x < w; x++) {
            const int X = X0 + x, Y = Y0 + y; if (X < 0 || Y < 0 || X >= 1280 || Y >= 720) continue;
            const uint8_t* s = &q.px[(size_t(y) * q.w + x) * 4]; const float al = s[3] / 255.0f; float* o = &c[(size_t(Y) * 1280 + X) * 3];
            for (int k = 0; k < 3; k++) o[k] = s[k] * al + o[k] * (1 - al);
        }
    }
    void blit(const Pic& q) { blit(q, q.x, q.y); }
};
// The caller's frame at a time (what feat_training_menu.cpp does each frame): back, card, panel, the cursor grown to `cur`, each slider's
// chevrons (flash on the newest lit one at `flash` 0..2, -1 none), the suggested mark, the meter at `meter`, the reply bars at `bars` 0..1
// of the way from plain to edited, the help bar and the guide strip.
static void compose(Frame& F, const Set& S, const WsView& v, const WsSprites& sp, float cur, int flash, float meter, float bars, bool sel_row = true)
{
    const WsGeom g = ws_geom(S, v);
    for (const Pic& p : paint_ws_back(S, v)) F.blit(p);
    F.blit(paint_ws_card(S, v)); F.blit(paint_ws_panel(S, v));
    for (size_t k = 0; k < g.row.size(); k++) {
        const WsRow& r = v.rows[size_t(v.scroll) + k];
        if (r.sel && v.focus == 1) F.blit(sp.cursor, g.row[k].x, g.row[k].y, int(sp.cursor.w * ws_ease_out(cur)));
        if (g.slot[k].empty()) continue;
        for (int i = 0; i < 7; i++) F.blit(ws_slot_lit(r.step, i) ? sp.chev_on[i] : sp.chev_off[i], g.slot[k][size_t(i)].x, g.slot[k][size_t(i)].y);
        if (r.sugg) { const WsRect& s = g.slot[k][size_t(ws_slot_of(r.sugg_step))]; F.blit(sp.chev_sugg[ws_slot_of(r.sugg_step)], s.x, s.y); }
        if (flash >= 0 && r.sel) { const WsRect& s = g.slot[k][size_t(ws_slot_of(r.step))]; F.blit(sp.flash[flash], s.x - 6, s.y - 6); }
        if (r.sel && r.sugg && r.step == r.sugg_step && flash >= 0) { const WsRect& s = g.slot[k][size_t(ws_slot_of(r.step))]; F.blit(sp.fire[flash], s.x + s.w / 2 - 32, s.y + s.h / 2 - 20); }
    }
    if (sel_row) F.blit(paint_ws_sel_row(S, v));   // the selected row's words over the cursor sweep
    F.blit(sp.meter_track, g.meter.x, g.meter.y); F.blit(sp.meter_fill, g.meter.x, g.meter.y, int(sp.meter_fill.w * std::clamp(meter, 0.0f, 1.0f)));
    if (v.show_bars && v.bars.ok) for (int i = 0; i < v.bars.n; i++) {
        F.blit(sp.bar_track, g.bar[i].x, g.bar[i].y);
        F.blit(sp.bar_plain, g.bar[i].x, g.bar[i].y, int(sp.bar_plain.w * v.bars.plain[i]));
        F.blit(sp.bar_edit, g.bar[i].x, g.bar[i].y, int(sp.bar_edit.w * ws_lerp(float(v.bars.plain[i]), float(v.bars.edited[i]), ws_ease_out(bars))));
    }
    F.blit(paint_help_a(S, v.help));
    View gv; gv.guide = { { jpart::PG_CROSS, -1, "Pick" }, { jpart::PG_CIRCLE, -1, "Back" } };
    F.blit(paint_guide(S, gv));
}
// PNG (stored deflate; no compression library): straight RGB
static uint32_t crc(const uint8_t* d, size_t n, uint32_t c = 0xFFFFFFFFu)
{
    for (size_t i = 0; i < n; i++) { c ^= d[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1))); }
    return c;
}
static void png(const std::string& path, const std::vector<uint8_t>& rgb, int w, int h)
{
    std::vector<uint8_t> raw; raw.reserve(size_t(w * 3 + 1) * h);
    for (int y = 0; y < h; y++) { raw.push_back(0); raw.insert(raw.end(), rgb.begin() + size_t(y) * w * 3, rgb.begin() + size_t(y + 1) * w * 3); }
    std::vector<uint8_t> z = { 0x78, 0x01 };
    uint32_t a1 = 1, a2 = 0;
    for (uint8_t b : raw) { a1 = (a1 + b) % 65521; a2 = (a2 + a1) % 65521; }
    for (size_t i = 0; i < raw.size(); i += 65535) {
        const size_t n = std::min<size_t>(65535, raw.size() - i);
        z.push_back(i + n >= raw.size() ? 1 : 0); z.push_back(uint8_t(n)); z.push_back(uint8_t(n >> 8)); z.push_back(uint8_t(~n)); z.push_back(uint8_t(~n >> 8));
        z.insert(z.end(), raw.begin() + i, raw.begin() + i + n);
    }
    const uint32_t ad = a2 << 16 | a1; for (int k = 3; k >= 0; k--) z.push_back(uint8_t(ad >> (8 * k)));
    FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    auto be = [f](uint32_t v) { const uint8_t b[4] = { uint8_t(v >> 24), uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v) }; std::fwrite(b, 1, 4, f); };
    auto chunk = [&](const char* t, const std::vector<uint8_t>& d) {
        be(uint32_t(d.size())); std::vector<uint8_t> td(t, t + 4); td.insert(td.end(), d.begin(), d.end());
        std::fwrite(td.data(), 1, td.size(), f); be(crc(td.data(), td.size()) ^ 0xFFFFFFFFu);
    };
    static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 }; std::fwrite(sig, 1, 8, f);
    std::vector<uint8_t> ih(13, 0); for (int k = 0; k < 4; k++) { ih[k] = uint8_t(w >> (24 - 8 * k)); ih[4 + k] = uint8_t(h >> (24 - 8 * k)); }
    ih[8] = 8; ih[9] = 2; chunk("IHDR", ih); chunk("IDAT", z); chunk("IEND", {});
    std::fclose(f);
}
static void shot(const char* dir, const std::string& name, const Frame& F)
{
    if (!dir) return;
    std::vector<uint8_t> b(F.c.size()); for (size_t i = 0; i < b.size(); i++) b[i] = uint8_t(std::clamp(F.c[i], 0.0f, 255.0f));
    png(std::string(dir) + "/" + name + ".png", b, 1280, 720);
}
// a strip of pictures (motion frames) side by side, for the eye
static void strip(const char* dir, const std::string& name, const std::vector<Pic>& ps, int cellw, int cellh)
{
    if (!dir || ps.empty()) return;
    const int W = cellw * int(ps.size()), H = cellh;
    std::vector<uint8_t> b(size_t(W) * H * 3, 40);
    for (size_t i = 0; i < ps.size(); i++) {
        const Pic& q = ps[i]; const int ox = int(i) * cellw + (cellw - q.w) / 2, oy = (cellh - q.h) / 2;
        for (int y = 0; y < q.h; y++) for (int x = 0; x < q.w; x++) {
            const int X = ox + x, Y = oy + y; if (X < int(i) * cellw || X >= int(i + 1) * cellw || Y < 0 || Y >= H) continue;
            const uint8_t* s = &q.px[(size_t(y) * q.w + x) * 4]; const float al = s[3] / 255.0f; uint8_t* o = &b[(size_t(Y) * W + X) * 3];
            for (int k = 0; k < 3; k++) o[k] = uint8_t(s[k] * al + o[k] * (1 - al));
        }
    }
    png(std::string(dir) + "/" + name + ".png", b, W, H);
}
static int gold_px(const Pic& p)
{
    int n = 0;
    for (size_t i = 0; i < p.px.size(); i += 4) n += p.px[i + 3] > 120 && p.px[i] > 200 && p.px[i + 1] > 150 && p.px[i + 2] < 150;
    return n;
}
// the frame's pixels inside a rect differ between two frames (count)
static int diff(const Frame& a, const Frame& b, const WsRect& r)
{
    int n = 0;
    for (int y = r.y; y < r.y + r.h; y++) for (int x = r.x; x < r.x + r.w; x++) { const size_t i = (size_t(y) * 1280 + x) * 3; n += std::fabs(a.c[i] - b.c[i]) + std::fabs(a.c[i + 1] - b.c[i + 1]) + std::fabs(a.c[i + 2] - b.c[i + 2]) > 6; }
    return n;
}
static void test_gate()
{
    Kit k;
    CHECK(ws_ok(k.S));
    const WsView v = simple_view(1);
    Set no = k.S; no.menu = nullptr;
    CHECK(!ws_ok(no) && paint_ws_card(no, v).w == 0 && paint_ws_panel(no, v).w == 0 && paint_ws_back(no, v).empty() && !ws_sprites(no).ok());
}
static void test_geom()
{
    Kit k;
    for (int bars = 0; bars < 2; bars++) {
        WsView v = simple_view(1); v.show_bars = bars != 0;
        v.toast = std::string(90, 'w');
        const WsGeom g = ws_geom(k.S, v);
        CHECK(on_screen(g.card) && on_screen(g.panel) && on_screen(g.dialog) && on_screen(g.toast) && on_screen(g.meter));
        CHECK(!overlap(g.card, g.panel));
        CHECK(g.card.y >= 144 && g.panel.y >= 144 && g.card.y + g.card.h <= kAHelpY && g.panel.y + g.panel.h <= kAHelpY);   // between the slab and the help bar
        CHECK(within(g.meter, g.card));
        CHECK(int(g.row.size()) == std::min(int(v.rows.size()), g.visible_rows) && g.slot.size() == g.row.size());
        CHECK(g.visible_rows == (bars ? kWsRowsBars : kWsRowsAll));
        for (size_t r = 0; r < g.row.size(); r++) {
            CHECK(within(g.row[r], g.panel));
            const bool slider = v.rows[r].type == 1;
            CHECK(g.slot[r].size() == (slider ? 7u : 0u));
            for (size_t i = 0; i < g.slot[r].size(); i++) {
                CHECK(within(g.slot[r][i], g.row[r]));
                if (i) CHECK(g.slot[r][i].x >= g.slot[r][i - 1].x + g.slot[r][i - 1].w);   // left to right, no overlap
            }
            if (slider) CHECK(g.slot[r][0].x - g.panel.x >= kWsLabelX + kWsLabelW + 20 && g.slot[r][6].x + g.slot[r][6].w - g.panel.x + 30 <= kWsValX);   // label | arrow | strip | arrow | value
        }
        if (bars) for (int i = 0; i < 3; i++) { CHECK(within(g.bar[i], g.panel)); for (const WsRect& r : g.row) CHECK(!overlap(g.bar[i], r)); }
        CHECK(g.toast.w <= 1220 && g.toast.x == (1280 - g.toast.w) / 2);
    }
}
static void test_sprites()
{
    Kit k;
    const WsSprites sp = ws_sprites(k.S);
    CHECK(sp.ok());
    const WsGeom g = ws_geom(k.S, simple_view(1));
    for (int i = 0; i < 7; i++) {
        CHECK(sp.chev_on[i].w == kWsSlotW && sp.chev_on[i].h == kWsSlotW && sp.chev_off[i].w == kWsSlotW && sp.chev_sugg[i].w == kWsSlotW);
        CHECK(opaque(sp.chev_on[i], 0, 0, kWsSlotW, kWsSlotW) > 60);
        long on = 0, off = 0; for (size_t q = 0; q < sp.chev_on[i].px.size(); q += 4) { on += sp.chev_on[i].px[q] * sp.chev_on[i].px[q + 3]; off += sp.chev_off[i].px[q] * sp.chev_off[i].px[q + 3]; }
        CHECK(off * 2 < on);   // unlit: grey and darker
        CHECK(gold_px(sp.chev_sugg[i]) > 20);
    }
    // the left half points left (mirrored): the chevron's tip is on the left for slots 0..2, on the right for 4..6
    auto tip_x = [](const Pic& p) { int best = -1; for (int x = 0; x < p.w; x++) if (p.px[(size_t(p.h / 2) * p.w + x) * 4 + 3] > 100) best = x; return best; };
    auto tail_x = [](const Pic& p) { for (int x = 0; x < p.w; x++) if (p.px[(size_t(p.h / 2) * p.w + x) * 4 + 3] > 100) return x; return -1; };
    // each half's direction: slots 4..6 (and the centre) point right, 0..2 left, read from the sprites themselves; and the same whatever way
    // the disc's picture faces (a "<" source is turned round)
    for (int i = 0; i < 7; i++) {
        CHECK(sp.chev_on[i].w > 0 && ws_points_right(ws_image(sp.chev_on[i])) == (i >= 3));
        CHECK(ws_points_right(ws_image(sp.chev_off[i])) == (i >= 3));
    }
    CHECK(ws_points_right(chevron(4)) && !ws_points_right(mirror_x(chevron(4))));
    {   Kit l; for (int q = 1; q <= 8; q++) l.m.level[q] = mirror_x(l.m.level[q]);   // the source pointing left
        const WsSprites sl = ws_sprites(l.S);
        for (int i = 0; i < 7; i++) CHECK(ws_points_right(ws_image(sl.chev_on[i])) == (i >= 3) && sl.chev_on[i].px == sp.chev_on[i].px); }
    (void)tip_x; (void)tail_x;
    CHECK(sp.cursor.w == g.row[0].w && sp.cursor.h == g.row[0].h);
    CHECK(sp.meter_fill.w == g.meter.w && sp.meter_fill.h == g.meter.h && sp.meter_track.w == g.meter.w);
    CHECK(sp.bar_track.w == g.bar[0].w && sp.bar_plain.w == g.bar[0].w && sp.bar_edit.w == g.bar[0].w && sp.bar_edit.h == g.bar[0].h);
    for (int f = 0; f < 3; f++) CHECK(sp.flash[f].w > 0 && sp.fire[f].w > 0);
    CHECK(opaque(sp.flash[0], 0, 0, sp.flash[0].w, sp.flash[0].h) > opaque(sp.flash[2], 0, 0, sp.flash[2].w, sp.flash[2].h) / 2);
    long f0 = 0, f2 = 0; for (size_t q = 3; q < sp.fire[0].px.size(); q += 4) { f0 += sp.fire[0].px[q]; f2 += sp.fire[2].px[q]; }
    CHECK(f0 > f2 * 2);   // strong to faint
    // without the game's grey chevron or a flame the pieces still come (grey stand-in); without the levels, no chevrons (never a drawn one)
    Kit n; for (auto& l : n.m.level) l = Image();
    const WsSprites sn = ws_sprites(n.S);
    CHECK(sn.chev_on[0].w == 0 && sn.chev_sugg[3].w == 0 && sn.cursor.w > 0);
}
// the suggested mark at every step -3..+3, for every suggested step: the slot shows it whether that chevron is lit or not
static void test_marker()
{
    Kit k; const WsSprites sp = ws_sprites(k.S);
    for (int step = -3; step <= 3; step++) {
        int lit = 0; for (int i = 0; i < 7; i++) lit += ws_slot_lit(step, i);
        CHECK(lit == std::abs(step) + 1);
        for (int sg = -3; sg <= 3; sg++) {
            WsView v = simple_view(1); v.rows[1].step = step; v.rows[1].sugg_step = sg; v.rows[1].sugg = true;
            WsView w = v; w.rows[1].sugg = false;
            Frame a, b; compose(a, k.S, v, sp, 1, -1, 0.86f, 1); compose(b, k.S, w, sp, 1, -1, 0.86f, 1);
            const WsGeom g = ws_geom(k.S, v);
            const WsRect s = g.slot[1][size_t(ws_slot_of(sg))];
            const int d = diff(a, b, s);
            CHECK(d > 25);   // visible over a lit and an unlit chevron
            for (int i = 0; i < 7; i++) if (i != ws_slot_of(sg)) CHECK(diff(a, b, g.slot[1][size_t(i)]) == 0);   // and only there
        }
    }
}
// the strings: up to 90 letters, every place: they are fitted (cut with "...") or wrapped inside their own place; nothing spills
static void test_strings()
{
    Kit k;
    const std::string s90 = "Mid range after your hit when it guards and you dash in from the far side, then jumps away";
    CHECK(s90.size() == 90);
    WsView v = simple_view(1), w = simple_view(1);
    for (WsRow& r : v.rows) { r.label = s90; r.value = s90; }
    v.name = s90; v.tags = s90 + " " + s90; v.level_word = s90; v.rtitle = s90; v.bars.situation = s90; v.cats = { s90, s90 };
    for (auto& x : v.bars.words) x = s90;
    const Pic pv = paint_ws_panel(k.S, v), pw = paint_ws_panel(k.S, w), cv = paint_ws_card(k.S, v);
    CHECK(pv.w == kWsPanW && pv.h == kWsPanH && cv.w == kWsCardW && cv.h == kWsCardH);
    // the slider strip's place stays free of words (the chevrons go there): long and short words give the same pixels there
    const WsGeom g = ws_geom(k.S, v);
    for (int r = 1; r <= 3; r++) {
        const WsRect s0 = g.slot[size_t(r)][0], s6 = g.slot[size_t(r)][6];
        const int x0 = s0.x - kWsPanX - 30, x1 = s6.x + s6.w - kWsPanX + 30, y0 = s0.y - kWsPanY, y1 = y0 + s0.h;
        int dd = 0; for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) for (int c = 0; c < 4; c++) dd += pv.px[(size_t(y) * pv.w + x) * 4 + c] != pw.px[(size_t(y) * pw.w + x) * 4 + c];
        CHECK(dd == 0);
    }
    // nothing reaches the panel's right frame (x >= W - 24) beyond what the frame itself has
    int edge = 0; for (int y = kWsRowY; y < kWsPanH - 20; y++) for (int x = kWsPanW - 24; x < kWsPanW - 14; x++) for (int c = 0; c < 3; c++) edge += pv.px[(size_t(y) * pv.w + x) * 4 + c] != pw.px[(size_t(y) * pw.w + x) * 4 + c];
    CHECK(edge == 0);
    // fitted words stay in their width
    for (float sc : { kWsRowSc, kWsValSc, 0.56f, 0.62f, 0.64f }) CHECK(ws_tw(k.S, ws_fit(k.S, s90, 200, sc), sc) <= 200.0f);
    for (const std::string& l : ws_wrap(k.S, s90 + " " + s90, kWsInfoW, 0.56f, 2)) CHECK(ws_tw(k.S, l, 0.56f) <= kWsInfoW);
    CHECK(ws_wrap(k.S, s90 + " " + s90, kWsInfoW, 0.56f, 2).back().find("...") != std::string::npos);
    // the card with a long name keeps the name out of the portrait: a 90-letter name with the same initials gives the same portrait pixels
    const Pic cw = paint_ws_card(k.S, w);
    WsView same = w; same.name = std::string("Kurosaki") + std::string(82, 'i');
    const Pic cs = paint_ws_card(k.S, same);
    int pk = 0; for (int y = kWsPortY; y < kWsPortY + kWsPortS; y++) for (int x = kWsPortX; x < kWsPortX + kWsPortS; x++) for (int c = 0; c < 3; c++) pk += cs.px[(size_t(y) * cs.w + x) * 4 + c] != cw.px[(size_t(y) * cw.w + x) * 4 + c];
    CHECK(pk == 0);
    CHECK(ws_initials("my ghost") == "MG" && ws_initials("") == "?" && ws_initials("Kurosaki") == "K");
}
// the situation plate fits the longest line the model makes (jgt::situation_words, capped at 60 letters by jgw) without "..."
static const char* const kLongSituations[] = { "Range unknown, you are in the air, ghost low on health.", "Point blank, you are being hit, ghost low on health.",
                                                "Mid range, you are attacking", "Mid range, you are in the air, ghost low on health.",
                                                "012345678901234567890123456789012345678901234567890123456789" };
static int situation_fit(const Set& S)
{
    int bad = 0;
    for (const char* x : kLongSituations) {
        float k = 0; const std::string f = ws_fit_shrink(S, x, float(kWsPanW - 30 - kWsSitX) - 20, kWsSitSc, kWsSitSc * 0.62f, &k);
        if (!ws_sit_fits(S, x) || f.find("...") != std::string::npos) { bad++; std::printf("situation cut: %s\n", x); }
    }
    return bad;
}
static void test_situation() { Kit k; CHECK(situation_fit(k.S) == 0); }
// the motion: pure functions; a frame at a fixed time is always the same picture
static void test_motion()
{
    CHECK(ws_ease_out(0) == 0.0f && ws_ease_out(1) == 1.0f && ws_ease_in(0) == 0.0f && ws_ease_in_out(1) == 1.0f && ws_ease_in_out(0.5f) == 0.5f);
    float prev = -1; for (int f = 0; f <= 8; f++) { const float e = ws_ease_out(ws_t(f, 8)); CHECK(e >= prev); prev = e; }
    CHECK(ws_ease_out(0.5f) > 0.8f);   // fast, then settles
    CHECK(ws_ease_out_back(0.7f) > 1.0f && std::fabs(ws_ease_out_back(1) - 1.0f) < 1e-5f);
    CHECK(ws_t(-3, 8) == 0.0f && ws_t(20, 8) == 1.0f && ws_t(4, 8) == 0.5f && ws_t(1, 0) == 1.0f);
    CHECK(ws_stagger(0, 1, 2, 8) == 0.0f && ws_stagger(2, 1, 2, 8) == 0.0f && ws_stagger(3, 1, 2, 8) > 0.0f && ws_stagger(10, 1, 2, 8) == 1.0f);
    bool back = true;
    CHECK(ws_flip_scale(0, 10, &back) == 1.0f && !back);
    CHECK(ws_flip_scale(5, 10, &back) == 0.0f && back);
    CHECK(ws_flip_scale(10, 10, &back) == 1.0f && back);
    CHECK(ws_ease_value(0.2f, 0.9f, 0, 8) == 0.2f && ws_ease_value(0.2f, 0.9f, 8, 8) == 0.9f);
    CHECK(ws_count_word("31%", 1) == "31%" && ws_count_word("31%", 0) == "0%" && ws_count_word("31%", 0.5f) == "27%");
    CHECK(ws_count_word("41 of 340", 1) == "41 of 340" && ws_count_word("Guard 0.8s", 1) == "Guard 0.8s");
    // the scalers: about the centre; 0 = nothing; 1 = the same
    Kit k; const Pic p = paint_ws_card(k.S, simple_view(1));
    const Pic h = scale_pic(p, 0.5f), x = scale_pic_x(p, 0.5f), z = scale_pic_x(p, 0.0f), o = scale_pic(p, 1.0f);
    CHECK(h.w == p.w / 2 && h.h == p.h / 2 && std::abs((h.x + h.w / 2) - (p.x + p.w / 2)) <= 1 && std::abs((h.y + h.h / 2) - (p.y + p.h / 2)) <= 1);
    CHECK(x.w == p.w / 2 && x.h == p.h && x.y == p.y && std::abs((x.x + x.w / 2) - (p.x + p.w / 2)) <= 1);
    CHECK(z.w == 0 && o.px == p.px);
    const Pic big = scale_pic(p, 1.08f); CHECK(big.w > p.w && big.x < p.x);   // the out-back overshoot
    // deterministic frames: the same time, the same picture
    const WsSprites sp = ws_sprites(k.S);
    for (int f : { 0, 3, 8 }) {
        Frame a, b; const WsView v = simple_view(1);
        compose(a, k.S, v, sp, ws_t(f, 6), f % 3, ws_ease_value(0, 0.86f, f, 10), ws_t(f, 8));
        compose(b, k.S, v, sp, ws_t(f, 6), f % 3, ws_ease_value(0, 0.86f, f, 10), ws_t(f, 8));
        CHECK(a.c == b.c);
    }
    CHECK(ws_alpha(p, 0.5f).px[3] == uint8_t(p.px[3] * 0.5f + 0.5f) && ws_alpha(p, 1.0f).px == p.px);
}
// the cache keys move with what each picture shows
static void test_keys()
{
    const WsView v = simple_view(1);
    WsView w = v; w.still = 0.80; CHECK(w.key_card() != v.key_card());
    w = v; w.level = 3; CHECK(w.key_card() != v.key_card());
    w = v; w.rows[1].step = 3; CHECK(w.key_panel() != v.key_panel());
    w = v; w.bars.edited[0] = 0.5; CHECK(w.key_panel() != v.key_panel());
    w = v; w.bars.ok = false; CHECK(w.key_panel() != v.key_panel());
    w = v; w.rows[1].floor_hi = true; CHECK(w.key_panel() != v.key_panel());
    w = v; w.help = "x"; CHECK(w.key_card() == v.key_card() && w.key_panel() == v.key_panel());
}
// the selected row's words stay readable over the cursor sweep: paint_ws_sel_row, blitted after it, brings them back (every row kind)
static void test_sel_row()
{
    Kit k; const WsSprites sp = ws_sprites(k.S);
    for (int sel = 0; sel < 5; sel++) {
        const WsView v = simple_view(sel);
        const Pic s = paint_ws_sel_row(k.S, v);
        const WsGeom g = ws_geom(k.S, v);
        CHECK(s.w == kWsPanW && s.h == kWsBandH && s.x == kWsPanX && s.y == g.row[size_t(sel)].y);
        Frame with, without; compose(with, k.S, v, sp, 1, -1, 0.86f, 1, true); compose(without, k.S, v, sp, 1, -1, 0.86f, 1, false);
        const WsRect lab = { kWsPanX + kWsLabelX, g.row[size_t(sel)].y + 6, 120, 26 };
        CHECK(diff(with, without, lab) > 80);   // the label is back over the sweep
        int white = 0;   // and it is the label's light ink
        for (int y = lab.y; y < lab.y + lab.h; y++) for (int x = lab.x; x < lab.x + lab.w; x++) { const float* c = &with.c[(size_t(y) * 1280 + x) * 3]; white += c[0] > 230 && c[1] > 230 && c[2] > 230; }
        CHECK(white > 60);
        // outside the selected row nothing changes
        for (size_t r = 0; r < g.row.size(); r++) if (int(r) != sel) CHECK(diff(with, without, g.row[r]) == 0);
        // its pixels are clear where the row has no words (the sweep shows through): the band's middle between label and value
        CHECK(opaque(s, kWsPanW - 60, 2, kWsPanW - 58, kWsBandH - 2) == 0);   // clear at the right end (the sweep shows through)
    }
    WsView none = simple_view(-1); CHECK(paint_ws_sel_row(k.S, none).w == 0);
    WsView left = simple_view(1); left.focus = 0; CHECK(paint_ws_sel_row(k.S, left).w == 0);
}
// the 60 % floor: the arrow on that side is dimmed (55 %), the other is not
static void test_floor()
{
    Kit k;
    WsView v = simple_view(1), w = v; w.rows[1].floor_hi = true;
    const Pic a = paint_ws_panel(k.S, v), b = paint_ws_panel(k.S, w);
    const WsGeom g = ws_geom(k.S, v);
    const WsRect s6 = g.slot[1][6], s0 = g.slot[1][0];
    auto sum = [&](const Pic& p, int x0, int x1) { long n = 0; const int y0 = s6.y - kWsPanY; for (int y = y0; y < y0 + s6.h; y++) for (int x = x0; x < x1; x++) n += p.px[(size_t(y) * p.w + x) * 4 + 1]; return n; };
    const int rx = s6.x + s6.w - kWsPanX, lx = s0.x - kWsPanX;
    CHECK(sum(b, rx, rx + 40) < sum(a, rx, rx + 40));   // right arrow dimmer
    CHECK(sum(b, lx - 40, lx) == sum(a, lx - 40, lx));  // left one as it was
}
static void renders(const Set& S0, const char* dir, const std::string& pre)
{
    if (!dir) return;
    struct { const Set& S; } k{ S0 }; const WsSprites sp = ws_sprites(k.S);
    { Frame F; compose(F, k.S, simple_view(1), sp, 1, -1, 0.86f, 1); shot(dir, pre + "ws_simple_slider", F); }
    { Frame F; compose(F, k.S, simple_view(4), sp, 1, -1, 0.86f, 1); shot(dir, pre + "ws_simple_still", F); }
    { Frame F; WsView v = simple_view(-1); v.focus = 0; compose(F, k.S, v, sp, 1, -1, 0.86f, 1); shot(dir, pre + "ws_simple_pages_focus", F); }
    { Frame F; WsView v = simple_view(2); v.rows[2].floor_hi = true; v.rows[2].step = 3; compose(F, k.S, v, sp, 1, 0, 0.61f, 1); shot(dir, pre + "ws_floor_reached", F); }
    { Frame F; WsView v = simple_view(1); v.show_bars = false; v.practice = true; v.name = "house"; v.tags = ""; compose(F, k.S, v, sp, 1, -1, 0.86f, 1); shot(dir, pre + "ws_practice_nobars", F); }
    {   Frame F; const std::string s90 = "Mid range after your hit when it guards and you dash in from the far side, then jumps away";
        WsView v = simple_view(1); for (WsRow& r : v.rows) { r.label = s90; r.value = s90; } v.name = s90; v.tags = s90 + " " + s90; v.bars.situation = s90; for (auto& x : v.bars.words) x = s90; v.help = s90;
        compose(F, k.S, v, sp, 1, -1, 0.86f, 1); shot(dir, pre + "ws_long_strings", F); }
    {   std::vector<Pic> ps;   // every step, each suggested step: the strip and its mark
        for (int sg = -3; sg <= 3; sg++) for (int st = -3; st <= 3; st++) {
            Canvas c; c.make(7 * kWsSlotPitch + 8, kWsSlotW + 8);
            Pic bg = finish(c, 0, 0);
            Frame F; WsView v = simple_view(1); v.rows[1].step = st; v.rows[1].sugg_step = sg; compose(F, k.S, v, sp, 1, -1, 0.86f, 1);
            const WsRect s0 = ws_geom(k.S, v).slot[1][0];
            Pic q; q.w = 7 * kWsSlotPitch; q.h = kWsSlotW; q.px.resize(size_t(q.w) * q.h * 4);
            for (int y = 0; y < q.h; y++) for (int x = 0; x < q.w; x++) { const float* s = &F.c[(size_t(s0.y + y) * 1280 + s0.x + x) * 3]; uint8_t* o = &q.px[(size_t(y) * q.w + x) * 4]; o[0] = uint8_t(s[0]); o[1] = uint8_t(s[1]); o[2] = uint8_t(s[2]); o[3] = 255; }
            ps.push_back(q); (void)bg;
        }
        // 7 x 7 grid: rows = suggested step, columns = step
        std::vector<uint8_t> b(size_t(7 * 250) * 7 * 40 * 3, 30);
        for (int i = 0; i < 49; i++) { const Pic& q = ps[size_t(i)]; const int ox = (i % 7) * 250 + 4, oy = (i / 7) * 40 + 4;
            for (int y = 0; y < q.h; y++) for (int x = 0; x < q.w; x++) for (int c = 0; c < 3; c++) b[(size_t(oy + y) * 1750 + ox + x) * 3 + c] = q.px[(size_t(y) * q.w + x) * 4 + c]; }
        png(std::string(dir) + "/" + pre + "ws_steps_grid.png", b, 1750, 280);
    }
    {   std::vector<Pic> fr;   // motion: the meter fills 0 -> 86 % over 10 frames, the reply bars ease over 8, the cursor grows over 6
        for (int f = 0; f <= 10; f++) {
            Frame F; compose(F, k.S, simple_view(1), sp, ws_t(f, 6), f < 3 ? f : -1, ws_ease_value(0, 0.86f, f, 10), ws_t(f, 8));
            if (f == 0 || f == 3 || f == 6 || f == 10) shot(dir, pre + "ws_motion_f" + std::to_string(f), F);
        }
        const Pic card = paint_ws_card(k.S, simple_view(1));
        WsView nv = simple_view(1); nv.tags = "Zoner, Combos long"; nv.still = 0.91;
        const Pic card2 = paint_ws_card(k.S, nv);
        for (int f = 0; f <= 10; f += 2) { bool back = false; const float s = ws_flip_scale(f, 10, &back); fr.push_back(scale_pic_x(back ? card2 : card, s)); }
        strip(dir, pre + "ws_card_flip", fr, 420, 420);
        std::vector<Pic> sc; const Pic pan = paint_ws_panel(k.S, simple_view(1));
        for (int f = 0; f <= 6; f++) sc.push_back(scale_pic(pan, std::max(0.05f, ws_ease_out_back(ws_t(f, 6)))));
        strip(dir, pre + "ws_scale_in", sc, 860, 440);
    }
    std::printf("ghost workshop renders (%s): %s\n", pre.c_str(), dir);
}
}   // namespace ws5b
static void test_ghost_workshop()
{
    ws5b::test_gate(); ws5b::test_geom(); ws5b::test_sprites(); ws5b::test_marker(); ws5b::test_strings(); ws5b::test_motion(); ws5b::test_keys(); ws5b::test_floor(); ws5b::test_sel_row(); ws5b::test_situation();
    const auto t0 = std::chrono::steady_clock::now();
    ws5b::Kit k; const jptskin::WsView v = ws5b::simple_view(1);
    for (int i = 0; i < 3; i++) { (void)jptskin::paint_ws_card(k.S, v); (void)jptskin::paint_ws_panel(k.S, v); }
    std::printf("ghost workshop card + panel: %.1f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 3.0);
    const char* shots = std::getenv("JSP_SHOTS");
    if (shots && *shots) {
        ws5b::renders(k.S, shots, "synth_");
        const char* data = std::getenv("JSP_DATA");
        if (data && *data) {   // the game's own art from the player's disc copy (private renders only)
            jpart::DirIo io(data); std::vector<std::string> log;
            jpart::Art a = jpart::load_art(io, log);
            jptskin::Set S; S.art = &a; S.extra = jptskin::load_extra(io, log); jptskin::load_words(io, S.words, log);
            const jpart::MenuA ma = jpart::load_menu_a(io, log); const jlface::Faces fa = jlface::build_all(ma, &a.font);
            S.menu = &ma; S.faces = &fa;
            std::printf("lane 5b desk: Style A %d, %s\n", int(S.style_a()), S.extra.summary().c_str());
            for (const std::string& l : log) std::printf("  %s\n", l.c_str());
            if (jptskin::ws_ok(S)) { CHECK(ws5b::situation_fit(S) == 0); ws5b::renders(S, shots, "disc_"); }
        }
    }
}

// ---- desk previews (private) ------------------------------------------------------------------------------------------------------------
static void ppm(const std::string& p, const std::vector<const jptskin::Pic*>& pics, const std::vector<uint8_t>& bg, int bw, int bh)
{
    std::vector<float> c(size_t(1280) * 720 * 3);
    for (int y = 0; y < 720; y++) for (int x = 0; x < 1280; x++) {
        float* o = &c[(size_t(y) * 1280 + x) * 3];
        if (!bg.empty() && bw == 1280 && bh == 720) { for (int k = 0; k < 3; k++) o[k] = bg[(size_t(y) * 1280 + x) * 3 + k]; }
        else { const float v = ((x / 16 + y / 16) & 1) ? 70.0f : 110.0f; o[0] = v; o[1] = v * 0.9f; o[2] = v * 0.8f; }
    }
    for (const jptskin::Pic* q : pics) for (int y = 0; y < q->h; y++) for (int x = 0; x < q->w; x++) {
        const int X = q->x + x, Y = q->y + y; if (X < 0 || Y < 0 || X >= 1280 || Y >= 720) continue;
        const uint8_t* s = &q->px[(size_t(y) * q->w + x) * 4]; const float a = s[3] / 255.0f; float* o = &c[(size_t(Y) * 1280 + X) * 3];
        for (int k = 0; k < 3; k++) o[k] = s[k] * a + o[k] * (1 - a);
    }
    FILE* f = std::fopen(p.c_str(), "wb"); if (!f) return;
    std::fprintf(f, "P6\n1280 720\n255\n");
    std::vector<uint8_t> b(c.size()); for (size_t i = 0; i < c.size(); i++) b[i] = uint8_t(std::clamp(c[i], 0.0f, 255.0f));
    std::fwrite(b.data(), 1, b.size(), f); std::fclose(f);
}
static std::vector<uint8_t> read_ppm(const char* p, int& w, int& h)
{
    std::vector<uint8_t> v; FILE* f = std::fopen(p, "rb"); if (!f) return v;
    int mx = 0; if (std::fscanf(f, "P6 %d %d %d", &w, &h, &mx) != 3) { std::fclose(f); return v; }
    std::fgetc(f); v.resize(size_t(w) * h * 3); if (std::fread(v.data(), 1, v.size(), f) != v.size()) v.clear(); std::fclose(f); return v;
}
static int desk(const char* data, const char* dir, const char* bgp)
{
    jpart::DirIo io(data); std::vector<std::string> log;
    const auto t0 = std::chrono::steady_clock::now();
    jpart::Art a = jpart::load_art(io, log);
    jptskin::Set S; S.art = &a; S.extra = jptskin::load_extra(io, log); jptskin::load_words(io, S.words, log);
    std::printf("read in %.0f ms: %s; %s; %zu words; usable %d\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(),
                a.summary().c_str(), S.extra.summary().c_str(), S.words.size(), int(S.usable()));
    for (auto& l : log) std::printf("  %s\n", l.c_str());
    if (!S.usable() || !dir) return S.usable() ? 0 : 1;
    int bw = 0, bh = 0; const std::vector<uint8_t> bg = bgp ? read_ppm(bgp, bw, bh) : std::vector<uint8_t>();
    const std::string d0 = std::string(dir) + "/";
    struct Page { const char* name; int cat, focus, sel; };
    const Page pages[] = { { "p0_cpu_left", 0, 0, 0 }, { "p1_cpu_right", 0, 1, 0 }, { "p2_system", 1, 1, 1 }, { "p3_reset", 2, 1, 4 }, { "p4_camera", 3, 1, 0 },
                           { "p5_skilltable", 4, 0, 0 }, { "p6_reselect", 5, 0, 0 }, { "p7_mainmenu", 6, 0, 0 } };
    for (const Page& pg : pages) {
        jptskin::View v = view(S, pg.cat, pg.focus, pg.sel);
        if (pg.cat == 0 && pg.focus == 1) { v.rows[1].value = "Fights"; v.rows[1].locked = true; }
        if (pg.focus == 1) v.guide = { { jpart::PG_LEFT, jpart::PG_RIGHT, S.word("BUT_045", "Switch") }, { jpart::PG_CIRCLE, -1, S.word("BUT_013", "Back") } };
        const auto t1 = std::chrono::steady_clock::now();
        const jptskin::Pic l = jptskin::paint_left(S, v), r = jptskin::paint_right(S, v), g = jptskin::paint_guide(S, v);
        std::printf("%s: %.1f ms\n", pg.name, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count());
        ppm(d0 + pg.name + ".ppm", { &l, &r, &g }, bg, bw, bh);
    }
    {   // STYLE A (lane menu-a): the same pages, plus the Ghost screens, in the Battle Modes look
        const jpart::MenuA ma = jpart::load_menu_a(io, log);
        const jlface::Faces fa = jlface::build_all(ma, &a.font);
        S.menu = &ma; S.faces = &fa;
        std::printf("Style A: %d; %s\n", int(S.style_a()), fa.summary().c_str());
        struct PA { const char* name; int cat, focus, sel; bool ghost; bool match; };
        const PA pa[] = { { "a0_cpu_left", 0, 0, 0, false, false }, { "a1_cpu_right", 0, 1, 0, false, false }, { "a2_reset", 2, 1, 1, false, false },
                          { "a3_camera", 3, 1, 2, false, false }, { "a4_skilltable", 4, 0, 0, false, false },
                          { "a5_ghost_left", 1, 0, 0, true, false }, { "a6_ghost_right", 1, 1, 0, true, false }, { "a7_ghost_match", 0, 1, 1, true, true }, { "a8_ghost_think", 0, 1, 2, true, true } };
        for (const PA& p : pa) {
            jptskin::View v;
            if (p.ghost) {
                jptskin::Flags f; f.groupcam = true; f.ghost_rows = 4; f.ghost_labels = { "Ghost", "Level", "Start Ghost Match", "Record my fights" };
                f.ghost_help = { "From 5 matches (a house ghost). Plays 1 on 1, real KOs, timer on.", "Easy, Normal, Hard or Full.", "Restarts this fight as a standard match.", "Off any time." };
                if (p.match) { f.ghost_match = true; f.ghost_cat = { 0, 0, 1, 2 }; f.ghost_cat_names = { "Ghost", "What would they do?", "This Match" }; }
                const std::vector<jptskin::Cat> m = jptskin::build_model(f, &S);
                v.cat = p.cat; v.focus = p.focus; v.sel = p.sel;
                for (const jptskin::Cat& c : m) { v.cats.push_back(c.name); v.cat_game.push_back(c.game_row ? 1 : 0); }
                const jptskin::Cat& c = m[size_t(p.cat)];
                v.rtitle = c.name;
                const char* vals[4] = { "house", "Normal", "", "Off" };
                for (size_t i = 0; i < c.opts.size(); i++) { jptskin::Row r; r.label = c.opts[i].label; r.value = vals[std::min<size_t>(i, 3)]; if (i == 2) r.kind = jptskin::K_ACTION; v.rows.push_back(r); }
                if (p.focus == 1 && !c.opts.empty()) v.help = c.opts[size_t(std::min<int>(p.sel, int(c.opts.size()) - 1))].help;
                v.comic = 5; v.gold = p.match ? "Ghost Match" : "Ghost";
                if (!p.match && p.focus == 1) {   // GT1: the first pause: "Fight <alias>" first, the style tags, the explainer card
                    v.rows[0].label = "Fight house (Normal)"; v.rows[0].kind = jptskin::K_ACTION; v.rows[0].value = ""; v.sel = 0;
                    v.tags = "Rushdown, Guards a lot";
                    v.help = jgt::kExplain[0] + std::string("\n") + jgt::kExplain[1] + "\n" + jgt::kExplain[2];
                }
                if (p.match && p.sel == 2) {   // "What would they do?": three shares and how sure
                    v.cat = 1; v.rtitle = "What would they do?"; v.rows.clear();
                    const char* const t[4][2] = { { "Most likely", "Dash in 46%" }, { "Next", "Guard 31%" }, { "Then", "Jump 12%" }, { "Sure", "High (214)" } };
                    for (auto& q : t) { jptskin::Row r; r.label = q[0]; r.value = q[1]; r.noarrows = true; v.rows.push_back(r); }
                    v.sel = 0; v.help = "Mid range. You are attacking. It leads on health.";
                }
            } else {
                v = view(S, p.cat, p.focus, p.sel);
                if (p.cat == 0 && p.focus == 1) { v.rows[1].value = "Fights"; v.rows[1].locked = true; }
                if (p.focus == 0) v.help = v.about;
            }
            v.guide = p.focus == 1 ? std::vector<jpskin::Guide>{ { jpart::PG_LEFT, jpart::PG_RIGHT, S.word("BUT_045", "Switch") }, { jpart::PG_CIRCLE, -1, S.word("BUT_013", "Back") } }
                                   : std::vector<jpskin::Guide>{ { jpart::PG_CROSS, -1, S.word("BUT_000", "Confirm") }, { jpart::PG_CIRCLE, -1, "Close menu" } };
            const auto t1 = std::chrono::steady_clock::now();
            const std::vector<jptskin::Pic> back = jptskin::paint_back_a(S, v);
            const jptskin::Pic l = jptskin::paint_list_a(S, v), r = jptskin::paint_panel_a(S, v), h = jptskin::paint_help_a(S, v.help), g = jptskin::paint_guide(S, v);
            std::printf("%s: %.1f ms\n", p.name, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t1).count());
            std::vector<const jptskin::Pic*> ps; for (const auto& b : back) ps.push_back(&b);
            ps.push_back(&h); ps.push_back(&l); ps.push_back(&r); ps.push_back(&g);
            ppm(d0 + p.name + ".ppm", ps, bg, bw, bh);
        }
        S.menu = nullptr; S.faces = nullptr;
    }
    // the row label: light and dark, plus their DXT5 round trip, on the page-1 menu's dark backdrop
    for (int dark = 0; dark < 2; dark++) {
        const std::vector<uint8_t> px = jptskin::label_rgba(a.font, "Training Mode", dark != 0);
        const Image back = jpart::decode_dxt(jptskin::dxt5_encode(px, 300, 43).data(), 13200, 300, 43, true);
        jptskin::Pic p; p.x = 40; p.y = 40 + 60 * dark; p.w = 300; p.h = 43; p.px = px;
        jptskin::Pic q = p; q.x = 400; q.px = back.px;
        ppm(d0 + "label_" + (dark ? "dark" : "light") + ".ppm", { &p, &q }, std::vector<uint8_t>(), 0, 0);
    }
    {   // every row label the port adds, light and dark; the title and the watermark
        std::vector<jptskin::Pic> ps; const char* const names[4] = { "Battle Modes", "Training Mode", "Impossible Mode", "Port Settings" };
        for (int i = 0; i < 4; i++) for (int dark = 0; dark < 2; dark++) { jptskin::Pic p; p.x = 20 + 320 * dark; p.y = 20 + 50 * i; p.w = 300; p.h = 43; p.px = jptskin::label_rgba(a.font, names[i], dark != 0); ps.push_back(p); }
        jptskin::Pic t; t.x = 20; t.y = 240; t.w = 512; t.h = 64; t.px = jptskin::styled_rgba(a.font, "Battle Modes", jptskin::TITLE); ps.push_back(t);
        jptskin::Pic m; m.x = 0; m.y = 320; m.w = 1024; m.h = 128; m.px = jptskin::styled_rgba(a.font, "Battle Modes", jptskin::MARK); ps.push_back(m);
        std::vector<const jptskin::Pic*> pp; for (auto& p : ps) pp.push_back(&p);
        ppm(d0 + "menu_pictures.ppm", pp, std::vector<uint8_t>(), 0, 0);
    }
    if (jptskin::fight_ok(S) && jptskin::keys_ok(S)) {   // the in-fight pieces over the fight
        const jptskin::Pic k = jptskin::paint_keyline(S), t = jptskin::paint_toast(S, "Positions saved"), r = jptskin::paint_readout(S, "Damage 1240 | Combo 7", "P1 HP 3712/4000 ST 82000/100000 | P2 HP 2760/4000 ST 100000/100000");
        ppm(d0 + "fight_pieces.ppm", { &k, &t, &r }, bg, bw, bh);
    } else std::printf("fight pieces: not every piece (fight %d keys %d)\n", int(jptskin::fight_ok(S)), int(jptskin::keys_ok(S)));
    return 0;
}

int main(int argc, char** argv)
{
    const char *data = nullptr, *dir = nullptr, *bg = nullptr;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--data")) data = argv[i + 1];
        else if (!std::strcmp(argv[i], "--preview")) dir = argv[i + 1];
        else if (!std::strcmp(argv[i], "--bg")) bg = argv[i + 1];
    }
    if (data) return desk(data, dir, bg);
    test_decode(); test_turns(); test_slots(); test_model(); test_usable(); test_paint(); test_wrap(); test_label(); test_fight(); test_styles(); test_resume(); test_after_match(); test_style_a(); test_hide(); test_ghost_workshop();
    std::printf(fails ? "train_skin_test: %d FAILED\n" : "train_skin_test: all passed\n", fails);
    return fails ? 1 : 0;
}

// ---- lane 5c: the Ghost Workshop's dialog (Why? card, Coming next, guided setup), help bar, guide strip and toast ------------------------
// Checks: a 90-letter help line is never cut (every word drawn, inside the bar), every setup step renders, the dialog at a fixed count is
// the same picture (and the numbers count up), every guide glyph is drawn, no win / loss count reaches the screen. Built from this tree
// alone (jsp_train_skin.h; no lane branch, no stubs). Desk renders only when JSP_SHOTS=<folder> is set (with JSP_DATA=<disc>/PS3_GAME/
// USRDIR/data/PS3 also the game's own art; else synthetic only): private, never committed. Runs before main(); its CHECKs count there.
#include <algorithm>
#include <cctype>
#include <cstdlib>
namespace lane5c {
static jpart::MenuA menu5c()
{
    jpart::MenuA m;
    m.comic_up[0] = solid(64, 64, 200, 0, 0, 255); m.comic_dn[0] = solid(64, 63, 200, 0, 0, 255); m.title_bar = solid(64, 92, 30, 30, 30, 230);
    m.sweep = solid(64, 42, 250, 200, 0, 255); m.help_pl = solid(64, 112, 20, 20, 20, 240); m.gold_line = solid(64, 16, 255, 200, 0, 255);
    m.fire = solid(32, 32, 255, 120, 0, 255); m.grade0 = solid(64, 16, 60, 60, 60, 255); m.grade1 = solid(64, 16, 255, 200, 0, 255);
    m.deco = solid(32, 32, 120, 0, 160, 255);
    for (int i = 0; i < 10; i++) m.level[i] = solid(16, 16, 255, uint8_t(240 - 20 * i), 0, 255);
    return m;
}
static jpart::Art art5c()
{
    jpart::Art a = art();
    for (int i = 0; i < 3; i++) a.win[i] = solid(32, 320, 40, 40, 60, 240);
    a.carsol = solid(64, 32, 255, 220, 0, 255); a.halftone = solid(64, 64, 80, 80, 80, 255); a.swirl = solid(64, 64, 120, 0, 0, 200);
    a.busy = solid(32, 32, 255, 255, 255, 255);
    // distinct glyph colours (the guide test finds each by its colour)
    const uint8_t col[jpart::PG_N][3] = { { 10, 20, 250 }, { 250, 20, 30 }, { 250, 140, 0 }, { 250, 140, 0 }, { 250, 140, 0 }, { 250, 140, 0 } };
    for (int i = 0; i < jpart::PG_N; i++) a.pad[i] = solid(64, 64, col[i][0], col[i][1], col[i][2], 255);
    return a;
}
static jptskin::Set set5c(const jpart::Art& a, const jpart::MenuA& m, const jlface::Faces& f)
{
    jptskin::Set S = set(a);
    S.extra.btn_square = solid(64, 64, 230, 0, 230, 255); S.extra.btn_triangle = solid(64, 64, 0, 230, 0, 255);
    S.extra.btn_select = solid(128, 64, 0, 230, 230, 255); S.extra.btn_r1 = solid(64, 64, 120, 60, 0, 255);
    S.extra.btn_l1 = solid(64, 64, 60, 120, 0, 255); S.extra.btn_start = solid(128, 64, 230, 230, 0, 255);
    S.menu = &m; S.faces = &f;
    return S;
}
static bool has_record(const std::string& s)   // a count next to a win / loss word, or a W-L record
{
    const std::string l = jptskin::ws5c_lower(s);
    static const char* const w[] = { " win", " wins", " loss", " losses", " victories", " defeats" };
    for (size_t i = 0; i < l.size(); i++) {
        if (l[i] < '0' || l[i] > '9') continue;
        size_t j = i; while (j < l.size() && l[j] >= '0' && l[j] <= '9') j++;
        for (const char* k : w) { const size_t n = std::strlen(k); if (l.compare(j, n, k) == 0 && (j + n == l.size() || !std::isalpha((unsigned char)l[j + n]))) return true; }
        if (j < l.size() && (l[j] == 'w' || l[j] == 'l') && (j + 1 == l.size() || l[j + 1] == ' ' || l[j + 1] == '-')) return true;
        if (j + 1 < l.size() && l[j] == '-' && l[j + 1] >= '0' && l[j + 1] <= '9') return true;
        i = j;
    }
    return l.find("w-l") != std::string::npos || l.find("w/l") != std::string::npos;
}
static jptskin::WsView card_view()
{
    jptskin::WsView v; v.screen = 4;
    jptskin::WsCard& k = v.card;
    k.title = "Close range guard"; k.from = "(from your 16 ghost matches)"; k.bars = true;
    k.big_a = "12%"; k.big_b = "31%"; k.label_a = "last 10 matches"; k.label_b = "your stronger matches";
    k.size_a = "41 of 340"; k.size_b = "88 of 284"; k.pa = 0.12; k.pb = 0.31;
    k.lines = { "You lose 38% of your health up close.", "Guarding up close is where your stronger matches differ." };
    k.act1 = "Practice: close guard drill"; k.act2 = "Ghost: Defence +2";
    return v;
}
static jptskin::WsView setup_view(int step)
{
    jptskin::WsView v; v.screen = 5;
    static const char* const t[5] = { "", "Name and icon", "Recordings", "Style", "Try it" };
    jptskin::WsSetup& s = v.setup; s.step = step; s.title = std::string("Step ") + std::to_string(step) + " of 4: " + t[step];
    s.back = step == 1 ? "Later" : "Back";
    if (step == 1) { s.body = "Your ghost is called KAZE, with Goku's icon."; s.body2 = "Square: another name for your ghost."; s.take = "Use this"; s.change = "Another name"; }
    if (step == 2) { s.body = "Turn on Record my fights? Your offline fights teach your ghost."; s.body2 = "Saved on this PC only, never uploaded. Off any time."; s.take = "Turn on"; s.change = "Not now"; }
    if (step == 3) { s.body = "My best: your ghost plays like your best matches."; s.body2 = "From your stronger matches: guards more up close, longer combos."; s.take = "Use My best"; s.change = "Another style"; }
    if (step == 4) { s.body = "Try it: fight your ghost once at Normal."; s.body2 = "Change anything later in My Ghost (Start, Ghost)."; s.take = "Fight it"; s.change = "Later"; }
    return v;
}
static jptskin::WsView kind_view(int kind, bool stopping = false)   // the Rebuild cards: 2 confirm, 3 progress (stopping: after Circle), 4 result
{
    jptskin::WsView v; v.screen = 4; jptskin::WsCard& k = v.card; k.kind = kind;
    if (kind == 2) { k.title = "Rebuild my ghost?"; k.lines = { "Your ghost learns again from your 24 picked matches.", "It takes about a minute. Your edits stay." }; k.act1 = "Rebuild"; }
    if (kind == 3) { k.title = "Rebuilding your ghost"; k.pa = 0.62; k.lines = { "Reading 15 of 24 matches", "Your old ghost stays until this is done. Circle: cancel." };
                     if (stopping) k.lines = { "Stopping...", "Your old ghost stays as it was." }; }
    if (kind == 4) { k.title = "Your ghost is rebuilt"; k.lines = { "From 24 matches: it now guards 31% up close.", "Original play 92%." }; k.act1 = "OK"; }
    return v;
}
static std::vector<jptskin::WsKey> all_keys()
{
    return { { 0, "Pick" }, { 1, "Back" }, { 2, "Move" }, { 3, "Change" }, { 4, "Use suggested" }, { 5, "Why?" }, { 6, "Reset" }, { 7, "Page" }, { 8, "Close" } };
}
static const char* const kTips[] = {   // design 7.9 + the model's " Triangle: Why?" ending, and worst cases of 90 letters
    "More attacks and dashes in, fewer waits. Only moves you really used. Triangle: Why?",
    "Guards more when you attack it, if it guarded there before. Triangle: Why?",
    "Bold: more heavy moves up close. Safe: backs off after being punished. Triangle: Why?",
    "Zoner: keeps away and uses specials far. Rushdown: closes in.",
    "Your ghost would stop playing like you",
    "Select + Triangle resets the drill. L1: last page, R1: next page, Square: use suggested",
    "WWWWWWWWWW MMMMMMMMMM WWWWWWWWWW MMMMMMMMMM WWWWWWWWWW MMMMMMMMMM WWWWWWWWWW MMMMMMMMMM WW",
    "Mid range, you attack: Guard 0.8s 27% (was 14%), Dash in 18% (was 22%), Light x2 16% now." };
static void check_help(const jptskin::Set& S, const char* tag)
{
    for (const char* t : kTips) {
        CHECK(std::strlen(t) <= 90);
        const jptskin::Ws5cHelp h = jptskin::ws5c_help_layout(S, t);
        std::string words; int glyphs = 0;
        CHECK(!h.lines.empty() && h.lines.size() <= 3 && h.width.size() == h.lines.size());
        for (size_t k = 0; k < h.lines.size(); k++) {
            CHECK(h.width[k] <= jptskin::kWs5cHelpW + 0.5f);
            for (const auto& u : h.lines[k]) {   // a glyph without its picture names itself in words ("L1 /", "Why?")
                if (u.glyph >= 0) { glyphs++; const std::string pre = jptskin::ws5c_glyph(S, u.glyph).pre; if (!pre.empty()) words += (words.empty() ? "" : " ") + pre; }
                else words += (words.empty() ? "" : " ") + u.s; }
        }
        std::vector<std::string> sink; jptskin::ws5c_sink() = &sink;
        const jptskin::Pic p = jptskin::paint_ws_help(S, t);
        jptskin::ws5c_sink() = nullptr;
        CHECK(inside(p) && p.y == jptskin::kAHelpY - 8);
        std::string drawn; for (const std::string& s : sink) drawn += (drawn.empty() ? "" : " ") + s;
        CHECK(drawn == words);                                // every word drawn
        CHECK(drawn.find("...") == std::string::npos);         // and none cut
        // the words drawn + the button words turned into glyphs = the whole line
        std::string plain; for (const char* q = t; *q; q++) if (*q != ' ' && *q != ':' && *q != '+') plain += *q;
        std::string got; for (char ch : drawn) if (ch != ' ' && ch != ':' && ch != '+') got += ch;
        CHECK(got.size() <= plain.size() && plain.size() - got.size() <= size_t(glyphs) * 8);
        if (std::strstr(t, "Triangle: Why?")) CHECK(glyphs >= 1 && drawn.find("Triangle") == std::string::npos);
        float wmax = 0; for (float w : h.width) wmax = std::max(wmax, w);
        std::printf("lane 5c help (%s): %zu line(s) at %.2f, widest %.0f of %.0f px, %d glyph(s): %.36s\n", tag, h.lines.size(), h.sc, wmax, jptskin::kWs5cHelpW, glyphs, t);
    }
}
static void test_lane5c()
{
    using namespace jptskin;
    // the scrub (owner 2026-11-30: no win / loss data)
    CHECK(ws5c_no_record("Guard up close in your 4 wins") == "Guard up close in your stronger matches");
    CHECK(ws5c_no_record("3 losses to Goku.") == "Your tougher matches to Goku.");
    CHECK(ws5c_no_record("70% in the matches you won") == "70% in your stronger matches" && ws5c_no_record("In matches you lost (36 of 120)") == "In tougher matches (36 of 120)");
    CHECK(ws5c_no_record("You won 4 of 9 and lost 5.") == "You won and lost.");
    CHECK(ws5c_no_record("Record: 3W-2L vs Goku") == "vs Goku");
    CHECK(ws5c_no_record("A 3-2 record here") == "A here");
    CHECK(ws5c_no_record("Guard 0.8s 27% (41 of 340)") == "Guard 0.8s 27% (41 of 340)");   // play numbers stay
    CHECK(ws5c_no_record("Defence +2, Aggression -1. Original play 86%") == "Defence +2, Aggression -1. Original play 86%");
    CHECK(!has_record(ws5c_no_record("your 12 wins, 3 losses, 3W 2L, W-L 4-1")));
    const jpart::Art a = art5c(); const jpart::MenuA m = menu5c(); const jlface::Faces none;
    const Set S = set5c(a, m, none);
    CHECK(S.style_a());
    check_help(S, "synthetic");
    // the dialog: the Why? card at a fixed count is the same picture; the numbers count up; the bars fill
    const WsView cv = card_view();
    std::vector<std::string> sink; ws5c_sink() = &sink;
    const Pic c0 = paint_ws_dialog(S, cv, 0.0f), c5 = paint_ws_dialog(S, cv, 0.5f), c5b = paint_ws_dialog(S, cv, 0.5f), c1 = paint_ws_dialog(S, cv, 1.0f);
    ws5c_sink() = nullptr;
    const WsRect dr = ws_geom(S, cv).dialog;
    CHECK(inside(c1) && c1.x == dr.x && c1.y == dr.y && c1.w == dr.w && c1.h == dr.h);
    CHECK(c5.px == c5b.px && c0.px != c5.px && c5.px != c1.px);
    auto has = [](const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); };
    CHECK(has(sink, "0%") && has(sink, "12%") && has(sink, "31%") && has(sink, ws_count_word("31%", 0.5f)));
    CHECK(has(sink, "0 of 0") && has(sink, ws_count_word("41 of 340", 0.5f)) && has(sink, "41 of 340"));   // the samples count up with the share
    CHECK(has(sink, "Practice: close guard drill") && has(sink, "Ghost: Defence +2") && has(sink, "Close"));
    for (const std::string& s : sink) CHECK(!has_record(s));
    // owner 2026-11-30 "i dont want the win vs loss data on the ghost showing": no won / lost / win / loss word on the Why? card, even when
    // the model hands over "the matches you won / lost" (the old wording of jga's non-best sides)
    { WsView wl = cv; wl.card.label_a = "the matches you lost"; wl.card.label_b = "matches you won"; wl.card.lines = { "In matches you lost (36 of 120). In matches you won: 70%." };
      std::vector<std::string> sk; ws5c_sink() = &sk; (void)paint_ws_dialog(S, wl, 1.0f); (void)paint_ws_dialog(S, cv, 0.4f); ws5c_sink() = nullptr;
      for (const std::string& s : sk) { std::string l = ws5c_lower(s); for (char& ch : l) if (!std::isalpha((unsigned char)ch)) ch = ' ';
          l = " " + l + " "; bool bad = false;
          for (const char* wd : { " won ", " lost ", " win ", " wins ", " loss ", " losses " }) bad = bad || l.find(wd) != std::string::npos;
          CHECK(!bad); if (bad) std::printf("  win / loss word shown: %s\n", s.c_str()); } }
    // a card carrying win / loss counts (a model that forgot no_record): none reaches the screen
    { WsView bad = cv; bad.card.lines = { "In your 4 wins you guard more; in your 3 losses less.", "Record: 4W-3L." }; bad.card.from = "(your 7 ghost matches, 4-3)";
      bad.card.label_b = "your 4 wins"; std::vector<std::string> sk; ws5c_sink() = &sk; (void)paint_ws_dialog(S, bad, 1.0f); ws5c_sink() = nullptr;
      for (const std::string& s : sk) { CHECK(!has_record(s)); if (has_record(s)) std::printf("  record shown: %s\n", s.c_str()); } }
    // a card without bars, and the Coming next card (7 lines, OK)
    { WsView nb = cv; nb.card.bars = false; CHECK(inside(paint_ws_dialog(S, nb, 1.0f))); }
    { WsView nx; nx.screen = 4; nx.card.kind = 1; nx.card.title = "Coming next"; nx.card.act1 = "OK";
      for (int i = 0; i < 7; i++) nx.card.lines.push_back("Line " + std::to_string(i));
      std::vector<std::string> sk; ws5c_sink() = &sk; CHECK(inside(paint_ws_dialog(S, nx, 0.0f))); ws5c_sink() = nullptr;
      CHECK(has(sk, "Line 6") && has(sk, "OK")); }
    // every setup step renders, each different; the step lights with the count (deterministic)
    std::vector<std::vector<uint8_t>> seen;
    for (int st = 1; st <= 4; st++) {
        const WsView sv = setup_view(st);
        std::vector<std::string> sk; ws5c_sink() = &sk;
        const Pic p0 = paint_ws_dialog(S, sv, 0.0f), p1 = paint_ws_dialog(S, sv, 1.0f), p1b = paint_ws_dialog(S, sv, 1.0f);
        ws5c_sink() = nullptr;
        CHECK(inside(p1) && opaque(p1, 0, 0, p1.w, p1.h) > p1.w * p1.h / 2);
        CHECK(p1.px == p1b.px && p0.px != p1.px);
        CHECK(has(sk, sv.setup.take) && has(sk, sv.setup.back) && has(sk, sv.setup.change) && has(sk, "Step " + std::to_string(st) + " of 4"));
        for (const std::string& s : sk) CHECK(!has_record(s));
        for (const auto& q : seen) CHECK(q != p1.px);
        seen.push_back(p1.px);
    }
    CHECK(paint_ws_dialog(S, WsView(), 1.0f).w == 0);   // screen 0: no dialog
    // the Rebuild cards: confirm (2), progress (3: one gauge, Circle reads Cancel), result (4)
    for (int kd = 2; kd <= 4; kd++) {
        std::vector<std::string> sk; ws5c_sink() = &sk; const Pic p = paint_ws_dialog(S, kind_view(kd), 1.0f); ws5c_sink() = nullptr;
        CHECK(inside(p) && p.w == dr.w);
        CHECK(has(sk, kd == 3 ? "Cancel" : "Close") && !has(sk, kd == 3 ? "Close" : "Cancel"));
        if (kd == 3) CHECK(has(sk, "62%") && has(sk, "Reading 15 of 24 matches"));
        for (const std::string& s : sk) CHECK(!has_record(s));
    }
    { std::vector<std::string> sk; ws5c_sink() = &sk; CHECK(inside(paint_ws_dialog(S, kind_view(3, true), 1.0f))); ws5c_sink() = nullptr;
      CHECK(has(sk, "Stopping...") && has(sk, "Your old ghost stays as it was.") && has(sk, "Cancel")); }
    // the guide strip: every glyph drawn (found by its colour at its place), on the game's strip, centred at the foot
    const std::vector<WsKey> keys = all_keys();
    const Ws5cGuide L = ws5c_guide_layout(S, keys);
    const Pic g = paint_ws_guide(S, keys);
    CHECK(inside(g) && g.y == kAGuideY && std::abs(g.x + g.w / 2 - 640) <= 1 && L.items.size() == 9);
    const int want[9][3] = { { 10, 20, 250 }, { 250, 20, 30 }, { 250, 140, 0 }, { 250, 140, 0 }, { 230, 0, 230 }, { 0, 230, 0 }, { 0, 230, 230 }, { 60, 120, 0 }, { 230, 230, 0 } };
    for (size_t i = 0; i < L.items.size() && i < 9; i++) {
        const Ws5cGuideItem& it = L.items[i];
        CHECK(it.g.a != nullptr && it.g.pre.empty());
        const int x = int(it.x + 4), y = int((39 - L.gh) / 2 + L.gh / 2);
        const uint8_t* p = &g.px[(size_t(y) * g.w + x) * 4];
        const bool okc = std::abs(p[0] - want[i][0]) < 8 && std::abs(p[1] - want[i][1]) < 8 && std::abs(p[2] - want[i][2]) < 8;
        CHECK(okc); if (!okc) std::printf("  glyph %zu at %d: %d %d %d\n", i, x, p[0], p[1], p[2]);
    }
    CHECK(L.items.size() == 9 && L.items[7].g.b != nullptr);   // L1 and R1 side by side
    { Set T = S; T.extra.btn_l1 = Image(); const Ws5cGlyph q = ws5c_glyph(T, 7); CHECK(q.a == &T.extra.btn_r1 && q.pre == "L1 /"); }
    { std::vector<WsKey> many; for (int i = 0; i < 4; i++) for (const WsKey& k : keys) many.push_back(k); CHECK(inside(paint_ws_guide(S, many))); }   // shrinks to fit
    // the toast: at WsGeom.toast, on the game's notice window, the words whole
    { const std::string t = "Defensive: Defence +2, Aggression -1. Original play 86%";
      WsView q; q.toast = t; const WsRect r = ws_geom(S, q).toast;
      std::vector<std::string> sk; ws5c_sink() = &sk; const Pic p = paint_ws_toast(S, t); ws5c_sink() = nullptr;
      CHECK(inside(p) && p.x == r.x && p.y == r.y && p.w == r.w && p.h == r.h);
      std::string all; for (const std::string& s : sk) all += s; CHECK(all == t);
      CHECK(paint_ws_toast(S, "").w == 0);
      // the meter's name is the model's (lane 5 renames "Still you" to "Original play"): drawn as given, never the old words
      { std::vector<std::string> s3; ws5c_sink() = &s3; (void)paint_ws_toast(S, "Defensive: Defence +2, Aggression -1. Original play 86%"); ws5c_sink() = nullptr;
        std::string all3; for (const std::string& x : s3) all3 += x;
        CHECK(all3 == "Defensive: Defence +2, Aggression -1. Original play 86%" && all3.find("Still you") == std::string::npos);
        CHECK(has(s3, "Original play ") && has(s3, "86%")); }
      std::vector<std::string> s2; ws5c_sink() = &s2; (void)paint_ws_toast(S, "Suggested: your 4 wins say Defence +2"); ws5c_sink() = nullptr;
      for (const std::string& s : s2) CHECK(!has_record(s)); }
    // paint cost (printed)
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 10; i++) (void)paint_ws_dialog(S, cv, i / 9.0f);
    std::printf("lane 5c: dialog frame %.1f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 10.0);
}
// desk renders (private; JSP_SHOTS set): the card counting up, Coming next, the four setup steps, help bars, the guide strip, the toast
static void shots(const jptskin::Set& S, const std::string& d, const char* tag)
{
    using namespace jptskin;
    const std::vector<WsKey> keys = all_keys();
    const Pic gd = paint_ws_guide(S, keys), hp = paint_ws_help(S, kTips[0]);
    auto one = [&](const std::string& name, const WsView& v, float count, const std::string& help) {
        const Pic dl = paint_ws_dialog(S, v, count), h = paint_ws_help(S, help);
        ppm(d + tag + "_" + name + ".ppm", { &h, &dl, &gd }, std::vector<uint8_t>(), 0, 0);
    };
    const WsView cv = card_view();
    for (float t : { 0.0f, 0.3f, 1.0f }) one("why_count" + std::to_string(int(t * 10)), cv, t, kTips[0]);
    WsView nx; nx.screen = 4; nx.card.kind = 1; nx.card.title = "Coming next"; nx.card.act1 = "OK";
    nx.card.lines = { "Full style: combo length, variety, risk, zoner or rushdown", "Moves: ban or favour any move you used", "Levels: a style for Easy, Normal and Hard",
                      "Your ghost's name and icon", "Training data: pick your matches, rebuild in game", "Your own drills: pick the spot, the goal, save them", "Wake-up and punish choices" };
    one("coming_next", nx, 1.0f, "What the next version adds. Cross: OK");
    for (int st = 1; st <= 4; st++) { one("setup" + std::to_string(st) + "_c0", setup_view(st), 0.0f, ""); one("setup" + std::to_string(st), setup_view(st), 1.0f, ""); }
    for (int kd = 2; kd <= 4; kd++) one("rebuild_kind" + std::to_string(kd), kind_view(kd), 1.0f, kd == 3 ? "Rebuilding your ghost from your picked matches." : "");
    one("rebuild_kind3_stopping", kind_view(3, true), 1.0f, "");
    std::vector<Pic> hs; for (size_t i = 0; i < sizeof(kTips) / sizeof(kTips[0]); i++) { Pic p = paint_ws_help(S, kTips[i]); p.y = int(i) * 84; hs.push_back(p); }
    std::vector<const Pic*> hp2; for (const Pic& p : hs) hp2.push_back(&p);
    ppm(d + tag + "_help_bars.ppm", hp2, std::vector<uint8_t>(), 0, 0);
    const Pic t1 = paint_ws_toast(S, "Defensive: Defence +2, Aggression -1. Original play 86%");
    Pic t2 = paint_ws_toast(S, "Combos +1: the suggested step. Original play 91%"); t2.y += 90;
    ppm(d + tag + "_toast_guide.ppm", { &t1, &t2, &hp, &gd }, std::vector<uint8_t>(), 0, 0);
}
static int run()
{
    test_lane5c();
    const char* dir = std::getenv("JSP_SHOTS");
    if (dir && *dir) {
        const std::string d = std::string(dir) + "/";
        { const jpart::Art a = art5c(); const jpart::MenuA m = menu5c(); const jlface::Faces none; shots(set5c(a, m, none), d, "synth"); }
        const char* data = std::getenv("JSP_DATA");
        if (data && *data) {   // the game's own art from the player's disc copy
            jpart::DirIo io(data); std::vector<std::string> log;
            jpart::Art a = jpart::load_art(io, log);
            jptskin::Set S; S.art = &a; S.extra = jptskin::load_extra(io, log); jptskin::load_words(io, S.words, log);
            const jpart::MenuA ma = jpart::load_menu_a(io, log); const jlface::Faces fa = jlface::build_all(ma, &a.font);
            S.menu = &ma; S.faces = &fa;
            std::printf("lane 5c desk: usable %d, Style A %d, %s, L1 glyph %d, Start glyph %d\n", int(S.usable()), int(S.style_a()), S.extra.summary().c_str(),
                        int(S.extra.btn_l1.ok()), int(S.extra.btn_start.ok()));
            for (const std::string& l : log) std::printf("  %s\n", l.c_str());
            if (S.usable()) { check_help(S, "disc font"); shots(S, d, "disc"); }
        }
    }
    return 0;
}
[[maybe_unused]] static const int registered = run();
}  // namespace lane5c

// ---- lane 5d: the ghost card (paint_ws_card) ------------------------------------------------------------------------------------------------
// Checks: its words never say "Still you" (owner 2026-11-30: "ORIGINAL PLAY", "min 60%") nor a win / loss count; it renders at every level
// and ORIGINAL PLAY value, the same picture twice (deterministic), with and without the game's card art (the fallback keeps a card); the
// meter's frames are pure functions of the frame number. Desk renders only with JSP_SHOTS (+ JSP_DATA for the game's own art): private,
// never committed. Runs before main(); its CHECKs count there.
namespace lane5d {
using namespace jptskin;
static bool says_still_you(const std::string& s) { const std::string l = ws5c_lower(s); return l.find("still you") != std::string::npos; }
static std::vector<std::string> words_of(const Ws5dWords& w) { return { w.tab, w.name, w.style, w.level, w.label, w.floor }; }
// the card with its meter (the caller's sprites at WsGeom.meter, the fill cut to `meter`), as one picture in card coordinates
static Pic card_with_meter(const Set& S, const WsSprites& sp, const WsView& v, float meter)
{
    const Pic card = paint_ws_card(S, v);
    if (card.w <= 0) return card;
    Canvas c; c.make(card.w, card.h);
    c.image(ws_image(card), 0, 0, float(card.w), float(card.h), 1.0f);
    const WsGeom g = ws_geom(S, v);
    const float mx = float(g.meter.x - card.x), my = float(g.meter.y - card.y);
    if (sp.meter_track.w > 0) c.image(ws_image(sp.meter_track), mx, my, float(sp.meter_track.w), float(sp.meter_track.h), 1.0f);
    const int cut = int(sp.meter_fill.w * std::clamp(meter, 0.0f, 1.0f));
    if (sp.meter_fill.w > 0 && cut > 0) c.image(ws_image(sp.meter_fill), 0, 0, float(cut), float(sp.meter_fill.h), mx, my, float(cut), float(sp.meter_fill.h), 1.0f);
    return finish(c, card.x, card.y);
}
static bool same(const Pic& a, const Pic& b) { return a.w == b.w && a.h == b.h && a.px == b.px; }
static int ink(const Pic& p) { int n = 0; for (size_t i = 3; i < p.px.size(); i += 4) n += p.px[i] > 0; return n; }
static void checks(const Set& S)
{
    const WsView v = ws5b::simple_view(1);
    for (bool pr : { false, true }) for (const char* t : { "", "Rushdown, Guards a lot", "Zoner, Combos long" }) {
        WsView w = v; w.practice = pr; w.tags = t;
        const Ws5dWords W = ws5d_card_words(w);
        for (const std::string& s : words_of(W)) { CHECK(!says_still_you(s)); CHECK(!lane5c::has_record(s)); }
        CHECK(W.label == "ORIGINAL PLAY" && W.floor == "min 60%");
        CHECK(W.style.empty() == std::string(t).empty());
    }
    CHECK(ws5d_lower("Rushdown, Guards a lot") == "rushdown, guards a lot" && ws5d_lower("AI rush") == "AI rush");
    const WsSprites sp = ws_sprites(S);
    for (int lvl = 0; lvl <= 5; lvl++) for (double st : { 0.0, 0.6, 0.86, 1.0 }) {
        WsView w = v; w.level = lvl; w.still = st; w.level_word = lvl <= 1 ? "Easy" : lvl == 2 ? "Normal" : "Hard";
        const Pic p = paint_ws_card(S, w);
        CHECK(p.w == kWsCardW && p.h == kWsCardH && p.x == kWsCardX && p.y == kWsCardY && ink(p) > p.w * p.h / 2);
        CHECK(same(p, paint_ws_card(S, w)));
    }
    // the meter: a frame at a fixed time is always the same picture, and later frames differ (it fills)
    WsView w = v; w.still = 0.86;
    const Pic f3 = card_with_meter(S, sp, w, ws_ease_value(0, 0.86f, 3, 10)), f3b = card_with_meter(S, sp, w, ws_ease_value(0, 0.86f, 3, 10));
    CHECK(same(f3, f3b));
    CHECK(!same(f3, card_with_meter(S, sp, w, ws_ease_value(0, 0.86f, 10, 10))));
    // the fallback: without the game's card art (Player Info card, frame, mask, label bar, digits, gauge) the card still draws
    Set bare = S; bare.extra.ws = WsArt(); bare.extra.ws5d.clear();
    const Pic fb = paint_ws_card(bare, w);
    CHECK(fb.w == kWsCardW && ink(fb) > fb.w * fb.h / 2);
    // a frame's window: a closed ring gives its inside; an empty picture gives none
    Image ring = solid(40, 30, 255, 200, 0, 255);
    for (int y = 4; y < 26; y++) for (int x = 5; x < 35; x++) ring.px[(size_t(y) * 40 + x) * 4 + 3] = 0;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    CHECK(ws5d_hole(ring, &x0, &y0, &x1, &y1) && x0 == 5 && y0 == 4 && x1 == 34 && y1 == 25);
    CHECK(!ws5d_hole(solid(40, 30, 0, 0, 0, 0), &x0, &y0, &x1, &y1));
    // the portrait clipped by a mask: nothing outside the mask's ink
    Image mask = solid(20, 20, 0, 0, 0, 0);
    for (int y = 0; y < 20; y++) for (int x = 0; x < 10; x++) mask.px[(size_t(y) * 20 + x) * 4 + 3] = 255;
    const Image mp = ws5d_masked(solid(50, 50, 255, 0, 0, 255), mask, 20, 20);
    CHECK(mp.px[(size_t(10) * 20 + 3) * 4 + 3] > 200 && mp.px[(size_t(10) * 20 + 16) * 4 + 3] == 0);
}
static void shots(const Set& S, const std::string& d, const std::string& tag)
{
    const WsSprites sp = ws_sprites(S);
    const char* dir = d.c_str();
    const WsView v = ws5b::simple_view(1);
    static const char* const nm[5] = { "", "Easy", "Normal", "Hard", "Very hard" };
    std::vector<Pic> lv;
    for (int lvl = 1; lvl <= 4; lvl++) {
        WsView w = v; w.level = lvl; w.level_word = nm[lvl]; w.still = std::min(1.0, 0.55 + 0.15 * lvl);
        lv.push_back(card_with_meter(S, sp, w, float(w.still)));
    }
    ws5b::strip(dir, tag + "_card_levels", lv, 420, 420);
    std::vector<Pic> vs;
    {   WsView w = v; w.still = 0.60; vs.push_back(card_with_meter(S, sp, w, 0.60f)); }
    {   WsView w = v; w.still = 1.0; w.practice = true; w.name = "house"; w.tags = ""; vs.push_back(card_with_meter(S, sp, w, 1.0f)); }
    {   WsView w = v; w.name = "Kurosaki the Long Named Ghost of Mid Range"; w.tags = "Zoner, Keeps away, Specials far, Combos long, Guards a lot"; w.focus = 0;
        vs.push_back(card_with_meter(S, sp, w, 0.86f)); }
    {   WsView w = v; for (const auto& kv : S.extra.portrait) { w.portrait = kv.first; break; } vs.push_back(card_with_meter(S, sp, w, 0.86f)); }
    ws5b::strip(dir, tag + "_card_values", vs, 420, 420);
    std::vector<Pic> mt;
    for (int f = 0; f <= 10; f += 2) mt.push_back(card_with_meter(S, sp, v, ws_ease_value(0, float(v.still), f, 10)));
    ws5b::strip(dir, tag + "_card_meter_anim", mt, 420, 420);
    {   // the finished setup flips the card (scale X 1 -> 0 -> 1), the meter riding with it
        WsView nv = v; nv.tags = "Zoner, Combos long"; nv.still = 0.91;
        const Pic c1 = card_with_meter(S, sp, v, float(v.still)), c2 = card_with_meter(S, sp, nv, float(nv.still));
        std::vector<Pic> fr;
        for (int f = 0; f <= 10; f += 2) { bool back = false; const float k = ws_flip_scale(f, 10, &back); fr.push_back(scale_pic_x(back ? c2 : c1, k)); }
        ws5b::strip(dir, tag + "_card_flip", fr, 420, 420);
    }
    Set bare = S; bare.extra.ws = WsArt(); bare.extra.ws5d.clear();
    const WsSprites sb = ws_sprites(bare);
    ws5b::strip(dir, tag + "_card_fallback", { card_with_meter(bare, sb, v, 0.86f) }, 420, 420);
    { ws5b::Frame F; ws5b::compose(F, S, ws5b::simple_view(4), sp, 1, -1, 0.86f, 1); ws5b::shot(dir, tag + "_screen", F); }
}
static int run()
{
    { ws5b::Kit k; checks(k.S); }
    const char* dir = std::getenv("JSP_SHOTS");
    if (dir && *dir) {
        const std::string d(dir);
        { ws5b::Kit k; shots(k.S, d, "synth5d"); }
        const char* data = std::getenv("JSP_DATA");
        if (data && *data) {   // the game's own art from the player's disc copy (private renders only)
            jpart::DirIo io(data); std::vector<std::string> log;
            jpart::Art a = jpart::load_art(io, log);
            Set S; S.art = &a; S.extra = load_extra(io, log); load_words(io, S.words, log);
            const jpart::MenuA ma = jpart::load_menu_a(io, log); const jlface::Faces fa = jlface::build_all(ma, &a.font);
            S.menu = &ma; S.faces = &fa;
            std::printf("lane 5d desk: Style A %d, card art: info %d frame %d mask %d bar %d digits %d gauge %d, portraits %d\n", int(S.style_a()),
                        int(S.extra.ws.info_pl.ok()), int(S.extra.ws.waku_gold.ok()), int(S.extra.ws.waku_mask.ok()), int(S.extra.ws.bar_long.ok()),
                        int(S.extra.ws.time_ok()), int(S.extra.ws.gauge_ok()), int(S.extra.portrait.size()));
            if (ws_ok(S)) { checks(S); shots(S, d, "disc5d"); }
        }
    }
    return 0;
}
[[maybe_unused]] static const int registered = run();
}  // namespace lane5d
// lane 5e ---- the Ghost Workshop's guided setup and Coming next card (ws5c_paint_setup, ws5c_paint_next and the ws5e_ helpers) -------------
// Checks: all four setup steps and Coming next render inside the dialog; a 90-letter body, body2 or item is never cut (every word drawn, no
// "..."); the same count is the same picture and the motion settles by count 1; the art fallback (no 5e pieces, no portrait) still draws
// every word. Desk renders only with JSP_SHOTS (+ JSP_DATA for the disc's art): private, never committed.
#include "../port/jsp/jsp_ghost_ui.h"   // lane 5's Coming next lines (jgw::next_card_line)
namespace lane5e {
using namespace jptskin;
static Ws5eArt art5e()
{
    Ws5eArt w;
    for (int i = 0; i < 3; i++) w.chip[i] = solid(64, 32, 160, 200, 170, 255);
    w.mark = solid(28, 26, 120, 120, 120, 255); w.check = solid(28, 26, 200, 20, 20, 255); w.cleared = solid(512, 11, 200, 60, 20, 255);
    w.frame = solid(140, 110, 230, 180, 20, 255); w.frame_mask = solid(120, 90, 0, 0, 0, 255);
    w.name_pl = solid(261, 40, 40, 40, 40, 255);
    return w;
}
static std::string words_of(const std::vector<std::string>& v) { std::string o; for (const std::string& s : v) o += (o.empty() ? "" : " ") + s; return o; }
static std::string squash(const std::string& s) { std::string o; for (char c : s) if (c != ' ') o += c; return o; }
static WsView next_view(bool rebuild_row = false)
{
    WsView nx; nx.screen = 4; nx.card.kind = 1; nx.card.title = "Coming next"; nx.card.act1 = "OK";
    for (int i = 0; i < jgw::kNextCount; i++) nx.card.lines.push_back(jgw::next_card_line(i, rebuild_row));   // lane 5's own strings
    return nx;
}
static const char* const kW90 = "Your ghost KAZE plays like you: guards up close, long combos, dashes in when you are open.";
static const char* const kW90b = "Saved on this PC only, and never uploaded anywhere at all. You can switch it off any time.";
static const char* const kN90 = "Wake-up and punish choices: pick what it does on wake-up, after a block and when it is hit";
static void check_all(const Set& S, const char* tag)
{
    const WsRect d = ws_geom(S, lane5c::setup_view(1)).dialog;
    CHECK(std::strlen(kW90) == 90 && std::strlen(kW90b) == 90 && std::strlen(kN90) == 90);
    // every step renders, inside the dialog, every word drawn whole (90 letters too), the same count = the same picture
    for (int st = 1; st <= 4; st++) for (int longer = 0; longer < 2; longer++) for (int face = 0; face < 2; face++) {
        WsView v = lane5c::setup_view(st); v.name = "KAZE"; v.portrait = face ? 7 : -1;
        if (longer) { v.setup.body = kW90; v.setup.body2 = kW90b; }
        std::vector<std::string> sink; ws5c_sink() = &sink;
        const Pic p = paint_ws_dialog(S, v, 1.0f);
        ws5c_sink() = nullptr;
        CHECK(p.w == d.w && p.h == d.h && p.x == d.x && p.y == d.y);
        const std::string all = squash(words_of(sink));
        CHECK(all.find(squash(v.setup.body)) != std::string::npos);
        CHECK(all.find(squash(v.setup.body2)) != std::string::npos);
        CHECK(all.find("...") == std::string::npos);
        if (st == 1) CHECK(all.find("KAZE") != std::string::npos);
        {   // the last line (and its descent) inside the info panel's stripes, clear of its bottom band
            Canvas probe; probe.make(1, 1);
            const float fw = st == 1 ? ws5e_face(probe, S, v, 0, 0, 104) : 0.0f;
            const Ws5eSetupFit F = ws5e_setup_fit(S, v, float(d.w), ws5e_body_top(S), fw);
            CHECK(F.box_h > 0 && F.box_y >= ws5e_body_top(S) - 0.01f && F.box_y + F.box_h <= 342.01f);
            CHECK(F.last_base + 0.3f * F.last_lh <= F.box_y + F.box_h - 22);   // above the panel's bottom band
            CHECK(F.box_y + F.box_h - F.content - 0.01f >= F.box_y + (F.box_h - F.content) * 0.5f - 0.01f);
            for (const std::string& l : F.b1.l) CHECK(ws_tw(S, l, F.b1.sc) <= F.tw + 0.5f);
            for (const std::string& l : F.b2.l) CHECK(ws_tw(S, l, F.b2.sc) <= F.tw + 0.5f);
            if (!v.setup.body2.empty()) CHECK(!F.b2.l.empty() && F.b2.l.back().back() == v.setup.body2.back());   // the final period kept
        }
        for (const std::string& w : sink) CHECK(!lane5c::has_record(w));
        const Pic q = paint_ws_dialog(S, v, 1.0f), h0 = paint_ws_dialog(S, v, 0.4f), h1 = paint_ws_dialog(S, v, 0.4f);
        CHECK(p.px == q.px && h0.px == h1.px);
    }
    // Coming next: every item whole (a 90-letter one too), deterministic, the rows settle by count 1
    WsView nx = next_view();
    nx.card.lines.back() = kN90;
    std::vector<std::string> sink; ws5c_sink() = &sink;
    const Pic a = paint_ws_dialog(S, nx, 1.0f);
    ws5c_sink() = nullptr;
    const std::string all = squash(words_of(sink));
    for (const std::string& l : nx.card.lines) CHECK(all.find(squash(l)) != std::string::npos);
    CHECK(all.find("...") == std::string::npos);
    for (const std::string& w : sink) CHECK(!lane5c::has_record(w));
    CHECK(a.px == paint_ws_dialog(S, nx, 1.0f).px && paint_ws_dialog(S, nx, 0.3f).px == paint_ws_dialog(S, nx, 0.3f).px);
    CHECK(a.px != paint_ws_dialog(S, nx, 0.0f).px);
    // every row inside the window's inner panel (between the rule and the button row), in order, none overlapping; the stock list and the long one
    const WsView qs[3] = { next_view(false), next_view(true), nx };
    for (int qi = 0; qi < 3; qi++) {
        const WsView& q = qs[qi];
        if (qi < 2) {   // lane 5's lines: every word drawn, no "..."
            std::vector<std::string> sk; ws5c_sink() = &sk; (void)paint_ws_dialog(S, q, 1.0f); ws5c_sink() = nullptr;
            const std::string got = squash(words_of(sk));
            for (const std::string& l : q.card.lines) CHECK(!l.empty() && l.find(": ") != std::string::npos && got.find(squash(l)) != std::string::npos);
            CHECK(got.find("...") == std::string::npos);
        }
        const std::vector<Ws5eNextRow> rows = ws5e_next_layout(S, q.card, float(d.w));
        CHECK(rows.size() == std::min<size_t>(7, q.card.lines.size()));
        float prev = kWs5eNextTop;
        for (const Ws5eNextRow& r : rows) { CHECK(r.y >= prev - 0.01f && r.y + r.h <= kWs5eNextBot + 0.01f && r.h > 0 && r.f.sc >= 0.5f); prev = r.y + r.h; }
        if (qi < 2) for (size_t i = 0; i < rows.size(); i++) CHECK(rows[i].f.l.size() == 1 && rows[i].f.sc >= 0.6f);   // the stock lines: one line each, full size
        const float tw = float(d.w) - 56 - (56 + 22) + 8;   // the words' room on the row plate
        for (const Ws5eNextRow& r : rows) CHECK(r.f.l.size() == 1 && ws_tw(S, r.f.l[0], r.f.sc) <= tw + 0.5f && r.lh <= r.h);   // every row one line, inside its plate
    }
    std::printf("lane 5e checks (%s): done\n", tag);
}
static void sheet5e(const Ws5eArt& w, const std::string& path)
{
    Canvas c; c.make(1280, 720);
    float x = 10, y = 10, rh = 0;
    auto put = [&](const Image& im) { if (!im.ok()) return; if (x + im.w > 1270) { x = 10; y += rh + 10; rh = 0; } c.image(im, x, y, float(im.w), float(im.h), 1.0f); x += im.w + 10; rh = std::max(rh, float(im.h)); };
    for (const Image& i : w.chip) put(i);
    put(w.mark); put(w.check); put(w.cleared); put(w.frame); put(w.frame_mask); put(w.name_pl);
    const Pic p = finish(c, 0, 0); ::ppm(path, { &p }, std::vector<uint8_t>(), 0, 0);
}
static void shots(const Set& S, const std::string& d, const char* tag)
{
    const Pic gd = paint_ws_guide(S, lane5c::all_keys());
    auto one = [&](const std::string& name, const WsView& v, float count) {
        const Pic dl = paint_ws_dialog(S, v, count);
        ::ppm(d + tag + "_" + name + ".ppm", { &dl, &gd }, std::vector<uint8_t>(), 0, 0);
    };
    for (int st = 1; st <= 4; st++) for (float t : { 0.0f, 0.5f, 1.0f }) {
        WsView v = lane5c::setup_view(st); v.name = "KAZE"; v.portrait = 7;
        one("setup" + std::to_string(st) + "_c" + std::to_string(int(t * 10)), v, t);
    }
    {   WsView v = lane5c::setup_view(1); v.name = "KAZE"; v.portrait = -1; v.setup.body = kW90; v.setup.body2 = kW90b;
        one("setup1_long", v, 1.0f); }
    for (float t : { 0.0f, 0.4f, 1.0f }) one("coming_next_c" + std::to_string(int(t * 10)), next_view(), t);
    one("coming_next_rebuild", next_view(true), 1.0f);
    {   WsView nx = next_view(); nx.card.lines.back() = kN90; one("coming_next_long", nx, 1.0f); }
}
static int run()
{
    using namespace lane5c;
    const jpart::Art a = art5c(); const jpart::MenuA m = menu5c(); const jlface::Faces none;
    Set S = set5c(a, m, none);
    check_all(S, "synthetic, no 5e art");
    S.extra.w5e = art5e(); S.extra.portrait[7] = solid(256, 220, 90, 140, 200, 255);
    check_all(S, "synthetic, 5e art");
    const char* dir = std::getenv("JSP_SHOTS");
    const char* data = std::getenv("JSP_DATA");
    if (dir && *dir && data && *data) {
        const std::string d = std::string(dir) + "/";
        jpart::DirIo io(data); std::vector<std::string> log;
        jpart::Art da = jpart::load_art(io, log);
        Set D; D.art = &da; D.extra = load_extra(io, log); load_words(io, D.words, log);
        const jpart::MenuA ma = jpart::load_menu_a(io, log); const jlface::Faces fa = jlface::build_all(ma, &da.font);
        D.menu = &ma; D.faces = &fa;
        const Ws5eArt& w = D.extra.w5e;
        std::printf("lane 5e desk: chips %d, marks %d, numerals %d, frame %d, name plate %d, cleared %d\n", int(w.chips_ok()), int(w.marks_ok()),
                    int(D.extra.w5c.steps_ok()), int(w.frame_ok()), int(w.name_pl.ok()), int(w.cleared.ok()));
        for (const std::string& l : log) std::printf("  %s\n", l.c_str());
        sheet5e(w, d + "art_5e_sheet.ppm");
        if (D.usable()) {
            check_all(D, "disc"); shots(D, d, "disc");
            Set F = D; F.extra.w5e = Ws5eArt(); F.extra.w5c = Ws5cArt(); check_all(F, "disc, no 5c / 5e art"); shots(F, d, "fallback");
        }
    }
    return 0;
}
[[maybe_unused]] static const int registered = run();
}  // namespace lane5e
