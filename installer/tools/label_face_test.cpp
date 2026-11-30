// Host test of the cut-out label faces (installer/port/jsp/jsp_label_face.h): the shear round trip, the letter cutter on synthetic label
// pictures in the three looks (drawn here: plain blocks with a rim or a glow, slanted; no game art), the width check, cap and base line,
// patched letters from a synthetic SpFt, render / render_fit, the "no face" case (the caller then writes SpFt: never a blank row), and the
// list of UI words that need patched letters on a face that lacks them. Synthetic data only.
//
// Desk use (NOT in CI; needs the player's own disc folder; writes only to a PRIVATE folder - never commit what it writes):
//   label_face_test --data <disc>/PS3_GAME/USRDIR/data/PS3 [--preview DIR]
#include "../port/jsp/jsp_label_face.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using jpart::Bytes;
using jpart::Image;

// a synthetic SpFt font: every printable char a 10 x 16 block (cap 16), line 24, base 20 (as train_skin_test)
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
    Image tex; tex.w = 1200; tex.h = 16; tex.px.assign(size_t(1200) * 16 * 4, 255);
    jpart::Font f;
    CHECK(jpart::spft_parse(s, tex, f));
    return f;
}
// width of a synthetic letter (upright core): 'i' / 'l' thin, 'm' / 'w' wide, the rest 10
static int lw(char c) { return c == 'i' || c == 'l' ? 4 : c == 'm' || c == 'w' || c == 'M' || c == 'W' ? 16 : 10; }
// A synthetic label picture in a look: the word's letters as blocks (capitals cap 22, lower case 15, base line y 40), 7 px apart, 4 px
// words apart extra, the look's fill and rim, then slanted by `slant`. 512 x 64 like the game's label pictures.
static Image label(const std::string& text, jlface::Look look, float slant)
{
    Image up; up.w = 440; up.h = 64; up.px.assign(size_t(up.w) * up.h * 4, 0);
    std::vector<uint8_t> body(size_t(up.w) * up.h, 0);
    int x = 14;
    for (char c : text) {
        if (c == ' ') { x += 9; continue; }
        const int h = (c >= 'A' && c <= 'Z') || c == 'l' || c == 'd' ? 22 : 15;
        for (int y = 40 - h; y < 40; y++) for (int xx = x; xx < x + lw(c); xx++) body[size_t(y) * up.w + xx] = 1;
        x += lw(c) + 7;
    }
    for (int y = 0; y < up.h; y++) for (int xx = 0; xx < up.w; xx++) {
        bool rim = false;
        for (int dy = -2; dy <= 2 && !rim; dy++) for (int dx = -2; dx <= 2; dx++) {
            const int X = xx + dx, Y = y + dy; if (X < 0 || Y < 0 || X >= up.w || Y >= up.h) continue;
            if (body[size_t(Y) * up.w + X]) { rim = true; break; }
        }
        uint8_t* p = &up.px[(size_t(y) * up.w + xx) * 4];
        const bool b = body[size_t(y) * up.w + xx] != 0;
        if (b) {
            if (look == jlface::CHROME_ON) { p[0] = p[1] = p[2] = 10; }
            else if (look == jlface::GOLD) { p[0] = 245; p[1] = uint8_t(200 - (y - 18) * 3); p[2] = 30; }
            else { p[0] = p[1] = p[2] = uint8_t(250 - (y - 18) * 2); }
            p[3] = 255;
        } else if (rim) {
            if (look == jlface::CHROME_ON) { p[0] = p[1] = p[2] = 255; p[3] = 210; }
            else if (look == jlface::GOLD) { p[0] = 90; p[1] = 36; p[2] = 8; p[3] = 255; }
            else { p[0] = p[1] = p[2] = 0; p[3] = 255; }
        }
    }
    Image it = jlface::shear(up, slant, true);
    Image o; o.w = 512; o.h = 64; o.px.assign(size_t(512) * 64 * 4, 0);
    for (int y = 0; y < 64; y++) std::copy_n(&it.px[size_t(y) * it.w * 4], size_t(std::min(512, it.w)) * 4, &o.px[size_t(y) * 512 * 4]);
    return o;
}

static void test_shear()
{
    Image a; a.w = 40; a.h = 20; a.px.assign(size_t(40) * 20 * 4, 0);
    for (int y = 0; y < 20; y++) for (int x = 10; x < 14; x++) { uint8_t* p = &a.px[(size_t(y) * 40 + x) * 4]; p[0] = p[1] = p[2] = p[3] = 255; }
    const Image s = jlface::shear(a, 0.5f, true);
    CHECK(s.w == 40 + 12 && s.h == 20);
    auto col = [](const Image& im, int y) { for (int x = 0; x < im.w; x++) if (im.px[(size_t(y) * im.w + x) * 4 + 3] > 128) return x; return -1; };
    CHECK(col(s, 19) == 10);                       // the bottom row stays
    CHECK(std::abs(col(s, 0) - (10 + 10)) <= 1);   // the top row leans right by s (h - 1)
    const Image u = jlface::shear(s, 0.5f, false); // back upright: the stroke is a column again (shifted by the pad)
    CHECK(std::abs(col(u, 0) - col(u, 19)) <= 1);
}

static void test_cut()
{
    using namespace jlface;
    const jpart::Font F = font();
    for (int look = 0; look < 3; look++) {
        const Look L = Look(look);
        std::vector<jpart::LabelSrc> src = { { "a", "Friendly Match", label("Friendly Match", L, 0.34f) }, { "b", "Sound Settings", label("Sound Settings", L, 0.34f) } };
        const Face f = build(L, src, &F);
        CHECK(f.sources == 2 && f.tried == 2);
        CHECK(std::fabs(f.slant - 0.34f) <= 0.021f); if (std::fabs(f.slant - 0.34f) > 0.021f) std::printf("  look %d slant %.3f\n", look, f.slant);
        for (char c : std::string("FriendlyMatchSoundSetgs")) CHECK(f.has(c));
        CHECK(!f.has('Z') && f.g.count('Z') && f.g.at('Z').patched);   // patched from SpFt
        CHECK(std::fabs(f.cap - 22.0f) <= 2.0f);
        CHECK(f.g.at('F').w >= 8 && f.g.at('F').w <= 13 && f.g.at('i').w <= 7 && f.g.at('M').w >= 13);
        CHECK(f.space > f.track);
        CHECK(f.patched_in("Skill table") == "kb");   // 'k' and 'b' are not in the two words
        const Label l = render(f, "Ghost Match", 23);
        CHECK(l.ok() && l.img.h == 46 && l.width > 23 * 4);
        const Label w = render_fit(f, "Ghost Match", 23, l.width * 0.8f);
        CHECK(w.ok() && w.width <= l.width * 0.8f + 1.0f);
        CHECK(render_fit(f, "Ghost Match", 23, 10).width >= l.width * 0.69f);   // never below 70 %
        // the patched letter carries the look: chrome off = light body, chrome on = dark body, gold = orange-gold
        const Glyph& z = f.g.at('Z');
        int bright = 0, dark = 0, gold = 0;
        for (size_t i = 0; i < z.img.px.size(); i += 4) if (z.img.px[i + 3] > 200) {
            const int r = z.img.px[i], g = z.img.px[i + 1], b = z.img.px[i + 2];
            bright += r + g + b > 600; dark += r + g + b < 60; gold += r > 200 && b < 90 && g > 100;
        }
        if (L == CHROME_OFF) CHECK(bright > 20); else if (L == CHROME_ON) CHECK(dark > 20); else CHECK(gold > 20);
    }
    // a wrong word (count does not match) is refused, nothing kept
    {
        std::vector<jpart::LabelSrc> src = { { "x", "Rank Matches", label("Rank Match", CHROME_OFF, 0.34f) } };
        const Face f = build(CHROME_OFF, src, &F);
        CHECK(f.sources == 0 && !f.ok() && f.g.empty() && !f.log.empty());
        CHECK(!render(f, "Ghost", 23).ok());   // no face: empty, the caller writes SpFt
    }
    // the width check: a letter 3x the median refused for a letter that is not wide
    {
        Image im = label("Abc", CHROME_OFF, 0.0f); Cut c;
        CHECK(auto_cut(im, CHROME_OFF, "Abc", c));
        CHECK(runs_of(jlface::shear(im, 0.0f, false), CHROME_OFF, 190, "Ab").empty());   // 3 runs for 2 letters
    }
}

// the UI words the menu writes in the chrome face and the letters they need patched on the US disc's chrome face (the art review's
// measured letter set): kept here so a new row label that needs a patch is seen
static void test_words()
{
    const std::string have = "-12ABCDEFGHIMNPRSUWacdefghiklmnoprstuvwy";
    jlface::Face f;
    for (char c : have) { jlface::Glyph g; g.cap = 10; g.w = 5; g.img.w = 1; g.img.h = 1; g.img.px.assign(4, 0); f.g[c] = g; }
    f.sources = 1;
    struct W { const char* s; const char* need; };
    const W ws[] = { { "CPU Settings", "" }, { "Ghost", "" }, { "System Settings", "" }, { "Position Reset", "" }, { "Camera / HUD", "/" },
                     { "Skill table", "b" }, { "Re-select character(s)", "()" }, { "Return to main menu", "" }, { "Restart", "" },
                     { "What would they do?", "?" }, { "This Match", "T" }, { "Training Menu", "T" }, { "Ghost Match", "" } };
    for (const W& w : ws) { const std::string p = f.patched_in(w.s); CHECK(p == w.need); if (p != w.need) std::printf("  %s: %s\n", w.s, p.c_str()); }
}

// ---- desk (private) -------------------------------------------------------------------------------------------------------------------
static void ppm(const std::string& p, const std::vector<std::pair<const Image*, std::pair<int, int>>>& ims, int W, int H)
{
    std::vector<float> c(size_t(W) * H * 3, 0);
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { float* o = &c[(size_t(y) * W + x) * 3]; o[0] = 50; o[1] = 70; o[2] = 50; }
    for (auto& q : ims) { const Image& im = *q.first;
        for (int y = 0; y < im.h; y++) for (int x = 0; x < im.w; x++) {
            const int X = q.second.first + x, Y = q.second.second + y; if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
            const uint8_t* s = &im.px[(size_t(y) * im.w + x) * 4]; const float a = s[3] / 255.0f; float* o = &c[(size_t(Y) * W + X) * 3];
            for (int k = 0; k < 3; k++) o[k] = s[k] * a + o[k] * (1 - a);
        } }
    FILE* f = std::fopen(p.c_str(), "wb"); if (!f) return;
    std::fprintf(f, "P6\n%d %d\n255\n", W, H);
    std::vector<uint8_t> b(c.size()); for (size_t i = 0; i < c.size(); i++) b[i] = uint8_t(std::clamp(c[i], 0.0f, 255.0f));
    std::fwrite(b.data(), 1, b.size(), f); std::fclose(f);
}
static int desk(const char* data, const char* dir)
{
    jpart::DirIo io(data); std::vector<std::string> log;
    const auto t0 = std::chrono::steady_clock::now();
    const jpart::Art a = jpart::load_art(io, log);
    const jpart::MenuA m = jpart::load_menu_a(io, log);
    const auto t1 = std::chrono::steady_clock::now();
    const jlface::Faces F = jlface::build_all(m, &a.font);
    const auto t2 = std::chrono::steady_clock::now();
    std::printf("read %.0f ms, faces %.0f ms; frame %d; %s\n", std::chrono::duration<double, std::milli>(t1 - t0).count(), std::chrono::duration<double, std::milli>(t2 - t1).count(),
                int(m.frame_ok()), F.summary().c_str());
    for (auto& l : log) std::printf("  load: %s\n", l.c_str());
    for (const jlface::Face* f : { &F.off, &F.on, &F.gold }) for (auto& l : f->log) std::printf("  cut: %s\n", l.c_str());
    if (!dir) return 0;
    const char* words[] = { "CPU Settings", "Ghost", "System Settings", "Position Reset", "Camera / HUD", "Skill table", "Re-select character(s)",
                            "Return to main menu", "What would they do?", "This Match", "Ghost Match", "Training Menu" };
    std::vector<jlface::Label> ls; std::vector<std::pair<const Image*, std::pair<int, int>>> at;
    int y = 10;
    for (const char* w : words) {
        ls.push_back(jlface::render(F.off, w, 23)); ls.push_back(jlface::render(F.on, w, 27)); ls.push_back(jlface::render(F.gold, w, 34));
        y += 70;
    }
    for (size_t i = 0; i < ls.size(); i++) at.push_back({ &ls[i].img, { int(10 + (i % 3) * 420 - ls[i].left + 20), int(10 + (i / 3) * 70) } });
    ppm(std::string(dir) + "/faces.ppm", at, 1280, y + 20);
    return 0;
}

int main(int argc, char** argv)
{
    const char *data = nullptr, *dir = nullptr;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--data")) data = argv[i + 1];
        else if (!std::strcmp(argv[i], "--preview")) dir = argv[i + 1];
    }
    if (data) return desk(data, dir);
    test_shear(); test_cut(); test_words();
    std::printf(fails ? "label_face_test: %d FAILED\n" : "label_face_test: all passed\n", fails);
    return fails ? 1 : 0;
}
