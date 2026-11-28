// Host test of the online menu drawing groundwork (installer/port/jsp/jsp_ui_draw.h, jsp_ui_text.h, jsp_online_art.h, jsp_ui_backdrop.h):
// pixel checks of every primitive on small synthetic canvases (anti-aliased edges, slant angle, insets and rims, gradient endpoints, the
// gold edge line, blur and shadow falloff, the shadow cache, halftone density and stagger, tinted / masked / mirrored blits, duotone and
// darken, the page tone), the heavy-italic text on a synthetic .jmf (gold ramp, rim, shadow, width, "..." cuts, right alignment, ASCII),
// the online art loader on synthetic packages (a missing package, a corrupt texture, garbage and flipped bytes, a throwing source: always
// exactly one log line, flat shapes instead), the backdrop composer and its cache (also on a worker thread), and a benchmark of a full
// page (backdrop plus panels) at 1280x720 and 1920x1080 on the CPU. Synthetic data only: no game files, no GPU; nothing is written.
//
// Desk use (NOT in CI; needs the player's own disc folder): ui_skin_test --data <disc>/PS3_GAME/USRDIR/data/PS3
// reads the online art the way the port would and prints only the log line, piece sizes and timings (no pixels are written anywhere).
#include "../port/jsp/jsp_ui_backdrop.h"

#include <chrono>
#include <memory>
#include <system_error>
#include <thread>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
#define CHECKF(c, ...) do { if (!(c)) { std::printf("FAIL line %d: %s: ", __LINE__, #c); std::printf(__VA_ARGS__); std::printf("\n"); fails++; } } while (0)
using namespace jpui;
using jpart::Bytes;

static void px(const Canvas& c, int x, int y, float o[4])   // straight 0..255 colour, alpha 0..1
{
    const float* d = &c.c[(size_t(y) * c.w + x) * 4];
    o[3] = d[3];
    for (int k = 0; k < 3; k++) o[k] = d[3] > 0 ? d[k] / d[3] * 255.0f : 0.0f;
}
static bool near(float a, float b, float tol) { return std::fabs(a - b) <= tol; }
static Canvas canvas(int w, int h) { Canvas c; c.make(w, h); return c; }

// ---- shapes --------------------------------------------------------------------------------------------------------------------------
static void test_shapes()
{
    // whole-pixel rectangle: exact
    Mask r = rect_mask(2, 3, 5, 4);
    CHECK(r.x == 2 && r.y == 3 && r.w == 5 && r.h == 4 && near(r.sum(), 20, 1e-3f));
    CHECK(r.at(2, 3) == 1.0f && r.at(6, 6) == 1.0f && r.at(1, 3) == 0.0f && r.at(7, 3) == 0.0f);
    // half-pixel left edge: that column half covered, area kept
    Mask h = rect_mask(2.5f, 3, 5, 4);
    CHECK(near(h.at(2, 4), 0.5f, 1e-3f) && near(h.at(7, 4), 0.5f, 1e-3f) && near(h.at(4, 4), 1.0f, 1e-4f) && near(h.sum(), 20, 1e-2f));
    // horizontal edge at a fractional y: within 1/32 (16 sub-rows)
    Mask v = rect_mask(0, 0.25f, 4, 2);
    CHECK(near(v.at(1, 0), 0.75f, 1.0f / 32) && near(v.at(1, 2), 0.25f, 1.0f / 32) && near(v.sum(), 8, 0.2f));
    // the design's plate: area (w - lean h) h, and the slant of its left edge is the lean (7 degrees)
    const float W = 100, H = 50;
    Mask p = para_mask(10, 10, W, H, kLean);
    CHECKF(near(p.sum(), (W - kLean * H) * H, 0.002f * W * H), "area %.2f want %.2f", p.sum(), (W - kLean * H) * H);
    auto left_edge = [&](int y) {   // x where coverage crosses 0.5 on row y
        for (int x = p.x; x < p.x + p.w - 1; x++) {
            const float a = p.at(x, y), b = p.at(x + 1, y);
            if (a < 0.5f && b >= 0.5f) return float(x) + (0.5f - a) / (b - a) + 0.5f;
            if (a >= 0.5f) return float(x) + 0.5f;
        }
        return -1.0f;
    };
    const float e1 = left_edge(14), e2 = left_edge(54), slope = (e1 - e2) / 40.0f;
    CHECKF(near(slope, kLean, 0.004f), "slope %.4f (%.2f deg) want %.4f", slope, std::atan(slope) * 57.2958f, kLean);
    CHECK(near(lean_deg(7), 0.1228f, 0.0005f) && near(std::atan(kLean) * 57.2958f, 6.84f, 0.02f));
    // anti-aliased edges: on every row at most two partly covered pixels at the slanted edge, solid inside, empty outside
    for (int y = 12; y < 58; y++) {
        int partial = 0;
        const float e = left_edge(y);
        for (int x = int(e) - 3; x < int(e) + 3; x++) { const float a = p.at(x, y); partial += a > 0.02f && a < 0.98f; }
        CHECKF(partial >= 1 && partial <= 2, "row %d: %d partial pixels", y, partial);
        CHECK(p.at(int(e) + 3, y) == 1.0f && p.at(int(e) - 3, y) == 0.0f);
    }
    // inset / outset of a rectangle and the rim between them
    const Contour rc{ { 0, 0 }, { 100, 0 }, { 100, 50 }, { 0, 50 } };
    const Contour in = inset(rc, 5), out = inset(rc, -3);
    CHECK(near(in[0].x, 5, 1e-3f) && near(in[0].y, 5, 1e-3f) && near(in[2].x, 95, 1e-3f) && near(in[2].y, 45, 1e-3f));
    CHECK(near(out[0].x, -3, 1e-3f) && near(out[2].y, 53, 1e-3f));
    CHECKF(near(ring_mask(rc, 5).sum(), 100 * 50 - 90 * 40, 2.0f), "ring %.1f", ring_mask(rc, 5).sum());
    CHECKF(near(ring_mask(rc, -3).sum(), 106 * 56 - 100 * 50, 2.0f), "outer ring %.1f", ring_mask(rc, -3).sum());
    const Contour ccw = reversed(rc);   // the other orientation insets the same way
    CHECK(near(inset(ccw, 5)[0].x, 5, 1e-3f) || near(inset(ccw, 5)[0].x, 95, 1e-3f));
    CHECK(near(ring_mask(ccw, 5).sum(), 1400, 2.0f));
    // the slanted plate's inset keeps its lean: corners move along the normals of slanted edges
    const Contour pc = para(0, 0, 100, 50), pi = inset(pc, 4);
    CHECK(near((pi[0].x - pi[3].x) / (pi[3].y - pi[0].y), kLean, 1e-3f));
    // clipped to the canvas
    Mask cm = para_mask(-20, -10, 80, 40, kLean, Clip{ 0, 0, 30, 20 });
    CHECK(cm.x == 0 && cm.y == 0 && cm.w == 30 && cm.h == 20 && cm.at(5, 5) == 1.0f);
    CHECK(poly_mask(Contour{}).empty() && poly_mask(Contour{ { 0, 0 }, { 10, 0 } }).sum() == 0.0f);
}

// ---- gradients and lines ---------------------------------------------------------------------------------------------------------------
static void test_gradients()
{
    float o[4];
    Canvas c = canvas(6, 10);
    vgrad(c, 0, 0, 6, 10, Ramp{ { 0.0f, { 0, 0, 0 } }, { 1.0f, { 255, 255, 255 } } });
    px(c, 2, 0, o); CHECK(near(o[0], 0, 0.01f) && near(o[3], 1, 1e-5f));
    px(c, 2, 9, o); CHECK(near(o[0], 255, 0.01f));
    float prev = -1;
    for (int y = 0; y < 10; y++) { px(c, 2, y, o); CHECK(o[0] > prev); prev = o[0]; }
    px(c, 2, 3, o); CHECK(near(o[0], 255 * 3 / 9.0f, 0.05f));
    Canvas hcv = canvas(11, 3);
    hgrad(hcv, 0, 0, 11, 3, Ramp{ { 0.0f, { 255, 0, 0 } }, { 0.5f, { 0, 255, 0 } }, { 1.0f, { 0, 0, 255, 0.0f } } });
    px(hcv, 0, 1, o); CHECK(near(o[0], 255, 0.01f) && near(o[1], 0, 0.01f) && near(o[3], 1, 1e-5f));
    px(hcv, 5, 1, o); CHECK(near(o[1], 255, 0.01f) && near(o[0], 0, 0.01f));
    CHECK(hcv.c[(1 * 11 + 10) * 4 + 3] == 0.0f);   // the last column is the last stop: alpha 0
    px(hcv, 8, 1, o); CHECK(near(o[3], 0.4f, 0.01f) && near(o[2], 255 * 0.6f, 0.5f));
    // a gradient through a slanted mask: gold from top (hi) to bottom (lo)
    Canvas g = canvas(80, 40);
    const Mask m = para_mask(5, 5, 70, 30, kLean, clip_of(g));
    fill_vgrad(g, m, gold_ramp(), 5, 34);
    px(g, 40, 5, o); CHECK(near(o[0], kGoldHi.r, 1) && near(o[1], kGoldHi.g, 1) && near(o[2], kGoldHi.b, 1));
    px(g, 40, 34, o); CHECK(near(o[1], kGoldLo.g, 1) && near(o[2], kGoldLo.b, 1));
    CHECK(g.c[(20 * 80 + 2) * 4 + 3] == 0.0f);    // outside the plate
    // the gold edge line: full gold at its start, fading along it, 2 px thick and anti-aliased across
    Canvas e = canvas(100, 40);
    edge_line(e, { 10, 20.5f }, { 90, 20.5f }, 2.0f, gold_fade_ramp());
    px(e, 11, 20, o); CHECK(near(o[0], kGold.r, 3) && near(o[1], kGold.g, 3) && near(o[3], 1.0f, 0.03f));
    px(e, 11, 19, o); CHECK(near(o[3], 0.5f, 0.05f));
    px(e, 11, 21, o); CHECK(near(o[3], 0.5f, 0.05f));
    CHECK(e.c[(18 * 100 + 11) * 4 + 3] == 0.0f && e.c[(22 * 100 + 11) * 4 + 3] == 0.0f);
    px(e, 88, 20, o); CHECK(o[3] < 0.08f);
    float last = 2;
    for (int x = 60; x < 89; x += 4) { px(e, x, 20, o); CHECK(o[3] < last); last = o[3]; }
    // a rim inside a polygon's edge
    Canvas rr = canvas(40, 40);
    rim(rr, Contour{ { 5, 5 }, { 35, 5 }, { 35, 35 }, { 5, 35 } }, 2.0f, { 200, 0, 0 });
    CHECK(rr.c[(20 * 40 + 6) * 4 + 3] == 1.0f && rr.c[(20 * 40 + 8) * 4 + 3] == 0.0f && rr.c[(20 * 40 + 4) * 4 + 3] == 0.0f);
}

// ---- blur, shadow ----------------------------------------------------------------------------------------------------------------------
static void test_shadow()
{
    const float sigma = 4;
    const Mask sq = rect_mask(0, 0, 40, 40);
    const Mask b = blur(sq, sigma);
    const auto r = box_radii(sigma);
    CHECK(b.x == -(r[0] + r[1] + r[2]) && b.w == 40 + 2 * (r[0] + r[1] + r[2]));
    CHECKF(near(b.sum(), 1600, 1600 * 0.005f), "sum %.1f", b.sum());   // blur keeps the mass
    CHECK(b.at(20, 20) > 0.99f);                                          // deep inside: solid
    CHECKF(near(b.at(0, 20), 0.5f, 0.07f) || near((b.at(0, 20) + b.at(-1, 20)) / 2, 0.5f, 0.05f), "edge %.3f %.3f", b.at(-1, 20), b.at(0, 20));
    // falloff: monotonic outward, about the Gaussian's tail (1 sigma out: ~0.16, 3 sigma: < 0.01)
    float prev = 2;
    for (int x = 10; x > b.x; x--) { CHECK(b.at(x, 20) <= prev + 1e-6f); prev = b.at(x, 20); }
    CHECKF(near(b.at(-int(sigma), 20), 0.159f, 0.05f), "1 sigma %.3f", b.at(-int(sigma), 20));
    CHECKF(b.at(-3 * int(sigma), 20) < 0.012f, "3 sigma %.4f", b.at(-3 * int(sigma), 20));
    CHECKF(b.at(b.x, 20) < 5e-3f, "reach %.4f", b.at(b.x, 20));   // the blur's reach ends at the buffer's edge
    // the cache: one blur per size
    ShadowCache sc;
    const Mask& a1 = sc.para(60, 30, kLean, 6);
    const Mask& a2 = sc.para(60, 30, kLean, 6);
    CHECK(&a1 == &a2 && sc.builds() == 1);
    sc.para(61, 30, kLean, 6);
    CHECK(sc.builds() == 2 && sc.size() == 2);
    sc.clear(); CHECK(sc.size() == 0);
    // drawn shifted, in its colour, at its alpha
    Canvas c = canvas(120, 120);
    shadow(c, b, 40, 30, { 0, 0, 0 }, 0.6f);
    float o[4]; px(c, 60, 50, o);
    CHECK(near(o[3], 0.6f, 0.01f) && near(o[0], 0, 0.01f));
    CHECK(c.c[(50 * 120 + 39 - 3 * int(sigma)) * 4 + 3] < 0.01f);
    CHECK(blur(sq, 0.1f).w == 40);   // tiny sigma: unchanged
    // dilate: one pixel grows to a (2r + 1) square
    Mask dot; dot.make(10, 10, 1, 1); dot.a[0] = 1;
    const Mask dl = dilate(dot, 3);
    CHECK(dl.x == 7 && dl.w == 7 && near(dl.sum(), 49, 1e-4f) && dl.at(7, 13) == 1.0f && dl.at(6, 10) == 0.0f);
    // blur_canvas: a flat canvas stays flat to its edges (edges repeated, no dark rim); a hard step becomes a smooth ramp
    Canvas flat = canvas(64, 32);
    fill(flat, rect_mask(0, 0, 64, 32), { 100, 150, 200 });
    const Canvas fb = blur_canvas(flat, 6);
    px(fb, 0, 0, o); CHECK(near(o[0], 100, 0.5f) && near(o[3], 1, 1e-3f));
    px(fb, 63, 31, o); CHECK(near(o[2], 200, 0.5f) && near(o[3], 1, 1e-3f));
    std::vector<uint8_t> fr;   // straight into RGBA8, dimmed by 40 %: flat stays flat, colour times 0.6, alpha kept
    CHECK(blur_rgba(flat, 12, fr, 0.4f) && fr.size() == size_t(64) * 32 * 4);
    CHECK(near(fr[0], 60, 1) && near(fr[1], 90, 1) && near(fr[2], 120, 1) && fr[3] == 255 && near(fr[(31 * 64 + 63) * 4 + 2], 120, 1));
    CHECK(!blur_rgba(Canvas(), 12, fr));
    Canvas step = canvas(64, 8);
    fill(step, rect_mask(0, 0, 32, 8), { 255, 255, 255 });
    fill(step, rect_mask(32, 0, 32, 8), { 0, 0, 0 });
    const Canvas sbl = blur_canvas(step, 4);
    float l0 = 999;
    bool mono = true;
    for (int x = 20; x < 44; x++) { px(sbl, x, 4, o); mono = mono && o[0] <= l0 + 0.5f; l0 = o[0]; }
    px(sbl, 31, 4, o); const float mid = o[0];
    CHECKF(mono && mid > 100 && mid < 200, "mid %.0f", mid);
    px(sbl, 4, 4, o); CHECK(o[0] > 250);
}

// ---- halftone --------------------------------------------------------------------------------------------------------------------------
static void test_halftone()
{
    for (const auto& [step, r] : { std::pair<int, float>{ 6, 1.0f }, { 7, 1.3f }, { 4, 0.8f } }) {
        const Halftone t(step, r);
        const float want = 3.14159f * r * r / float(step * step);
        CHECKF(near(t.density(), want, want * 0.15f), "step %d r %.1f: density %.4f want %.4f", step, r, t.density(), want);
        Canvas c = canvas(84, 84);
        t.draw(c, 0, 0, 84, 84, { 255, 255, 255 }, 60 / 255.0f);
        double s = 0;
        for (int i = 0; i < 84 * 84; i++) s += c.c[size_t(i) * 4 + 3];
        CHECKF(near(float(s / (84 * 84)), t.density() * 60 / 255.0f, 0.002f), "drawn density %.4f", float(s / (84 * 84)));
    }
    // the stagger: a dot on (0, 0) and (3, 6), none on (0, 6) with step 6
    const Halftone t(6, 1.0f);
    CHECK(t.at(0, 0) > 0.9f && t.at(6, 0) > 0.9f && t.at(3, 6) > 0.9f && t.at(0, 6) < 0.05f && t.at(3, 3) == 0.0f);
    // low alpha: a dot centre gets the alpha; inside a mask only
    Canvas c = canvas(30, 30);
    const Mask m = rect_mask(0, 0, 15, 30);
    t.draw(c, 0, 0, 30, 30, { 150, 150, 156 }, 60 / 255.0f, &m);
    float o[4]; px(c, 12, 12, o);
    CHECK(near(o[3], 60 / 255.0f, 0.01f) && near(o[0], 150, 0.5f));
    CHECK(c.c[(12 * 30 + 18) * 4 + 3] == 0.0f);
}

// ---- pictures and tone filters ---------------------------------------------------------------------------------------------------------
static Image solid(int w, int h, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    Image im; im.w = w; im.h = h; im.px.resize(size_t(w) * h * 4);
    for (size_t i = 0; i < im.px.size(); i += 4) { im.px[i] = r; im.px[i + 1] = g; im.px[i + 2] = b; im.px[i + 3] = a; }
    return im;
}
static void test_pictures()
{
    float o[4];
    // tint multiplies; alpha scales
    Canvas c = canvas(8, 8);
    Tint t; t.r = 1; t.g = 0.5f; t.b = 0;
    image(c, solid(2, 2, 255, 255, 255, 255), 0, 0, 8, 8, 0.5f, t);
    px(c, 4, 4, o); CHECK(near(o[0], 255, 0.5f) && near(o[1], 127.5f, 0.5f) && near(o[2], 0, 0.5f) && near(o[3], 0.5f, 1e-3f));
    // mix 1: a flat silhouette in the tint colour (person icons in gold / grey), the picture's alpha kept
    Canvas s = canvas(8, 8);
    Tint gold; gold.to = kGold; gold.mix = 1;
    image(s, solid(2, 2, 10, 200, 90, 128), 0, 0, 8, 8, 1.0f, gold);
    px(s, 3, 3, o); CHECK(near(o[0], kGold.r, 0.6f) && near(o[1], kGold.g, 0.6f) && near(o[3], 128 / 255.0f, 2e-3f));
    // mirrored: left red / right blue swaps
    Image lr = solid(2, 1, 255, 0, 0, 255);
    lr.px[4] = 0; lr.px[6] = 255;
    Canvas f = canvas(20, 2);
    image(f, lr, 0, 0, 20, 2, 1.0f, Tint(), nullptr, true);
    px(f, 1, 0, o); CHECK(o[2] > 250 && o[0] < 5);
    px(f, 18, 0, o); CHECK(o[0] > 250 && o[2] < 5);
    // through a mask (an art window's alpha ramp): coverage scales the picture
    Canvas w = canvas(20, 4);
    Mask ramp; ramp.make(0, 0, 20, 4);
    for (int x = 0; x < 20; x++) for (int y = 0; y < 4; y++) ramp.a[size_t(y) * 20 + x] = x / 19.0f;
    image(w, solid(4, 4, 255, 255, 255, 255), 0, 0, 20, 4, 1.0f, Tint(), &ramp);
    CHECK(w.c[3] == 0.0f && near(w.c[(2 * 20 + 19) * 4 + 3], 1.0f, 1e-4f) && near(w.c[(2 * 20 + 10) * 4 + 3], 10 / 19.0f, 1e-3f));
    // a canvas blitted onto another (the cached backdrop under the live layers)
    Canvas src = canvas(4, 4), dst = canvas(10, 10);
    fill(src, rect_mask(0, 0, 4, 4), { 0, 0, 255 }, 0.5f);
    fill(dst, rect_mask(0, 0, 10, 10), { 255, 0, 0 });
    blit(dst, src, 3, 3);
    px(dst, 4, 4, o); CHECK(near(o[0], 127.5f, 0.5f) && near(o[2], 127.5f, 0.5f) && near(o[3], 1, 1e-4f));
    px(dst, 1, 1, o); CHECK(near(o[0], 255, 0.1f) && o[2] < 0.1f);
    blit(dst, src, 8, 8);   // clipped at the corner, no overrun
    // alpha_mask: the silhouette of a picture
    Image half = solid(2, 2, 255, 255, 255, 255); half.px[3] = 0; half.px[11] = 0;   // left column transparent
    const Mask am = alpha_mask(half, 0, 0, 10, 10);
    CHECK(am.at(2, 5) == 0.0f && am.at(7, 5) == 1.0f);
    // duotone: luminance onto dark / mid / light, alpha kept, only in the region
    Canvas d = canvas(3, 2);
    const float lv[3] = { 0, 0.5f, 1 };
    for (int x = 0; x < 3; x++) { float* p = &d.c[size_t(x) * 4]; p[0] = p[1] = p[2] = lv[x] * 0.8f; p[3] = 0.8f; }
    for (int x = 0; x < 3; x++) { float* p = &d.c[size_t(3 + x) * 4]; p[0] = p[1] = p[2] = 0.4f; p[3] = 1; }
    duotone(d, 0, 0, 3, 1, { 8, 8, 10 }, { 42, 36, 16 }, { 110, 86, 24 });
    px(d, 0, 0, o); CHECK(near(o[0], 8, 0.6f) && near(o[3], 0.8f, 1e-4f));
    px(d, 1, 0, o); CHECK(near(o[0], 42, 0.6f) && near(o[1], 36, 0.6f));
    px(d, 2, 0, o); CHECK(near(o[0], 110, 0.6f) && near(o[1], 86, 0.6f) && near(o[2], 24, 0.6f));
    px(d, 1, 1, o); CHECK(near(o[0], 102, 0.6f));   // untouched
    darken(d, 0, 1, 3, 1, 0.5f);
    px(d, 1, 1, o); CHECK(near(o[0], 51, 0.6f));
    // tone_image (the page tone): the darkest pixel goes to `dark`, the lightest to `light`, transparency reads as white paper
    Image g; g.w = 4; g.h = 1; g.px = { 50, 50, 50, 255, 100, 100, 100, 255, 200, 200, 200, 255, 0, 0, 0, 0 };
    const Image tn = tone_image(g, 0, 0, 4, 1, { 162, 162, 168 }, { 207, 207, 211 }, { 236, 236, 238 }, 0.0f);
    CHECK(tn.ok() && tn.px[0] == 162 && tn.px[2] == 168 && tn.px[12] == 236 && tn.px[15] == 255 && tn.px[4] > 162 && tn.px[4] < tn.px[8]);
    const Image tf = tone_image(g, 0, 0, 4, 1, { 0, 0, 0 }, { 128, 128, 128 }, { 255, 255, 255 }, 0.0f, true);
    CHECK(tf.px[12] == 0 && tf.px[0] == 255);   // mirrored
    CHECK(!tone_image(Image(), 0, 0, 1, 1, {}, {}, {}).ok());
}

// ---- text ------------------------------------------------------------------------------------------------------------------------------
// A .jmf in the layout of menu_font_art.py: every glyph a 12 x 20 cell, baseline row 15, cap 10, advance 10 px; plane 2 (rim) fills
// columns 1..10 rows 3..16, plane 3 (body) columns 2..9 rows 5..14; the space has no cell.
static Bytes make_jmf(int nst = 6, int cw = 12, int chh = 20, int base = 15, int cap = 10)
{
    const int first = 32, count = 95, per = 1024 / cw, rows = (count + per - 1) / per, stride = rows * chh, aw = 1024, ah = stride * nst;
    Bytes b(40 + size_t(count) * 16 + size_t(aw) * ah * 4, 0);
    auto w32 = [&b](size_t o, uint32_t v) { for (int k = 0; k < 4; k++) b[o + k] = uint8_t(v >> (8 * k)); };
    auto w16 = [&b](size_t o, uint32_t v) { b[o] = uint8_t(v); b[o + 1] = uint8_t(v >> 8); };
    std::memcpy(b.data(), "JMF1", 4);
    const uint32_t h[9] = { uint32_t(aw), uint32_t(ah), uint32_t(nst), uint32_t(first), uint32_t(count), uint32_t(chh), uint32_t(base), uint32_t(stride), uint32_t(cap) };
    for (int i = 0; i < 9; i++) w32(4 + size_t(i) * 4, h[i]);
    uint8_t* at = &b[40 + size_t(count) * 16];
    for (int g = 0; g < count; g++) {
        const int gx = (g % per) * cw, gy = (g / per) * chh;
        const size_t r = 40 + size_t(g) * 16;
        const bool space = g == 0;
        w16(r, uint32_t(gx)); w16(r + 2, uint32_t(gy)); w16(r + 4, space ? 0 : uint32_t(cw)); w16(r + 6, 0); w16(r + 8, 10 * 16);
        if (space) continue;
        for (int p = 0; p < nst; p++)
            for (int y = 0; y < chh; y++)
                for (int x = 0; x < cw; x++) {
                    const bool rimp = x >= 1 && x <= 10 && y >= 3 && y <= 16, body = x >= 2 && x <= 9 && y >= 5 && y <= 14;
                    const bool on = p == 2 ? rimp : p == 3 ? body : p == 0 ? rimp : false;
                    uint8_t* q = &at[((size_t(gy) + size_t(p) * stride + y) * aw + gx + x) * 4];
                    const uint8_t v = p == 2 ? 0 : 255;
                    q[0] = q[1] = q[2] = v; q[3] = on ? 255 : 0;
                }
    }
    return b;
}
static void test_text()
{
    Jmf f;
    std::string why;
    const Bytes good = make_jmf();
    CHECK(jmf_parse(good, f, &why) && f.ok() && f.planes() && f.cap == 10 && f.base == 15);
    CHECK(near(f.width("AAA", 2.0f), 60, 1e-4f) && near(f.width("", 1.0f), 0, 0));
    // refused: wrong magic, truncated, a header that lies, a cell outside the atlas, no glyphs
    Jmf bad;
    Bytes b1 = good; b1[0] = 'X'; CHECK(!jmf_parse(b1, bad));
    Bytes b2(good.begin(), good.end() - 1); CHECK(!jmf_parse(b2, bad));
    Bytes b3 = good; b3[24] = 0xFF; b3[25] = 0x7F; CHECK(!jmf_parse(b3, bad));   // cell_h huge
    Bytes b4 = good; b4[40 + 16 * 5] = 0xF8; b4[40 + 16 * 5 + 1] = 0x03; CHECK(!jmf_parse(b4, bad, &why) && why.find("outside") != std::string::npos);   // x = 1016 + 12 > 1024
    Bytes b5 = good; b5[20] = 0; CHECK(!jmf_parse(b5, bad));
    CHECK(!jmf_parse(Bytes(), bad) && !jmf_load("Z:/no/such/menu_font.jmf", bad));
    // gold heavy text: the body runs gold from its top (hi) to its bottom (lo); the rim shows round it in the rim colour
    Canvas c = canvas(80, 50);
    HeavyStyle st;   // gold ramp over the cap height (base - 10 .. base + 2)
    const float adv = heavy_text(c, f, 20, 30, "AA", 1.0f, st);
    CHECK(near(adv, 20, 1e-4f));
    float o[4];
    // glyph 0 cell at x 20, top 30 - 15 = 15: body columns 22..29, rows 20..29; rim columns 21..30, rows 18..31
    px(c, 25, 20, o); const float top_g = o[1];
    px(c, 25, 29, o); const float bot_g = o[1];
    // the ramp runs from the cap top (row 20: hi) to 2 px under the baseline (row 32): body row 29 is at t 0.75
    CHECKF(near(top_g, kGoldHi.g, 1.5f) && near(bot_g, 190 - 66 * (0.30f / 0.55f), 2.0f) && near(o[3], 1, 1e-3f), "gold top g %.0f bottom g %.0f", top_g, bot_g);
    float pg = 999;
    for (int y = 20; y < 30; y++) { px(c, 25, y, o); CHECK(o[1] < pg); pg = o[1]; }
    px(c, 25, 20, o); CHECK(near(o[0], 255, 2) && near(o[2], kGoldHi.b, 12));
    px(c, 21, 25, o); CHECK(near(o[0], 10, 1) && near(o[3], 1, 1e-3f));   // rim
    CHECK(c.c[(25 * 80 + 19) * 4 + 3] == 0.0f);
    // shadow: a hard shadow of the whole label shifted (3, 3) at 0.7
    Canvas sh = canvas(80, 50);
    HeavyStyle ss; ss.shadow = { 0, 0, 0, 0.7f }; ss.shadow_dx = 3; ss.shadow_dy = 3; ss.rim.a = 0;
    heavy_text(sh, f, 20, 30, "A", 1.0f, ss);
    px(sh, 32, 33, o); CHECK(near(o[3], 0.7f, 0.02f) && o[0] < 1);   // right of the rim (col 30), inside the shifted silhouette (to col 33)
    px(sh, 25, 25, o); CHECK(o[0] > 200);                             // body on top
    CHECK(sh.c[(25 * 80 + 35) * 4 + 3] == 0.0f);
    // soft shadow: blurred, so it reaches further out at lower alpha
    Canvas sb = canvas(80, 50);
    ss.shadow_blur = 2; heavy_text(sb, f, 20, 30, "A", 1.0f, ss);
    px(sb, 35, 33, o); CHECK(o[3] > 0.01f && o[3] < 0.5f);
    // ellipsis and boxes (every glyph advances 10 px)
    auto wf = [&](const std::string& q) { return f.width(q, 1.0f); };
    CHECK(ellipsize("ABCDEFGHIJ", 100, wf) == "ABCDEFGHIJ");
    CHECK(ellipsize("ABCDEFGHIJ", 65, wf) == "ABC...");
    CHECK(ellipsize("AB DEFGHIJ", 65, wf) == "AB...");   // trailing space dropped
    CHECK(ellipsize("ABCDEFGHIJ", 35, wf).empty());
    Canvas bx = canvas(200, 40);
    const Box box{ 40, 5, 100, 30 };
    CHECK(heavy_box(bx, f, box, "ABC", 1.0f, RIGHT) == "ABC");
    // right aligned: the last glyph's body ends at the box's right edge (pen 110..140, body cols +2..+9)
    const int base = int(box.y + (box.h + 10) / 2);
    CHECK(bx.c[(size_t(base - 5) * 200 + 138) * 4 + 3] > 0.9f && bx.c[(size_t(base - 5) * 200 + 142) * 4 + 3] == 0.0f);
    CHECK(bx.c[(size_t(base - 5) * 200 + 111) * 4 + 3] > 0.9f && bx.c[(size_t(base - 5) * 200 + 100) * 4 + 3] == 0.0f);
    CHECK(heavy_box(bx, f, box, "ABCDEFGHIJKLMN", 1.0f, LEFT) == "ABCDEFG...");
    Canvas cc = canvas(200, 40);
    heavy_box(cc, f, box, "AB", 1.0f, CENTER);   // pens 80, 90: bodies 82..99
    CHECK(cc.c[(size_t(base - 5) * 200 + 82) * 4 + 3] > 0.9f && cc.c[(size_t(base - 5) * 200 + 79) * 4 + 3] == 0.0f);
    // ASCII only: anything else prints '?' (one per UTF-8 sequence)
    CHECK(ascii("\xC3\x89t\xC3\xA9 \x01ok\xE2\x82\xAC") == "?t? ?ok?");
    CHECK(near(f.width("\xC3\xA9", 1.0f), 10, 1e-4f));
    // a 2-style atlas (no planes): drawn as the body, no rim, no crash
    Jmf old;
    CHECK(jmf_parse(make_jmf(2), old) && !old.planes());
    Canvas oc = canvas(80, 50);
    heavy_text(oc, old, 20, 30, "A", 1.0f);
    px(oc, 25, 25, o); CHECK(o[3] > 0.9f);
    // scaled: 2x makes the body twice as wide
    Canvas s2 = canvas(120, 80);
    heavy_text(s2, f, 10, 60, "A", 2.0f);
    px(s2, 15, 50, o); const float g15 = o[1]; px(s2, 28, 50, o); const float g28 = o[1]; px(s2, 31, 50, o);
    CHECKF(g15 > 150 && g28 > 150 && o[1] < 40 && o[3] > 0.6f, "%.0f %.0f %.0f", g15, g28, o[1]);   // body to x 29, then the rim (its edge at 32)
    // body_box with the game's system font (jpart::Font): right aligned, cut
    jpart::Font gf;
    gf.atlas = solid(8, 8, 255, 255, 255, 255); gf.line = 8; gf.base = 7; gf.cap = 6;
    for (auto& q : gf.g) { q.ok = true; q.w = 5; q.h = 6; q.ax = 0; q.ay = 0; q.l = 0; q.r = 1; q.top = 1; }
    gf.g[0].w = 0;
    Canvas bb = canvas(100, 20);
    CHECK(body_box(bb, gf, Box{ 10, 0, 50, 20 }, "Player name that is long", 1.0f, RIGHT, { 228, 228, 234 }) == "Playe...");   // 6 px a letter, 50 px
    CHECK(bb.c[(10 * 100 + 58) * 4 + 3] > 0.9f && bb.c[(10 * 100 + 61) * 4 + 3] == 0.0f);
}

// ---- review REVIEW-SKIN.md: broken inputs never crash, hang or allocate without bound ------------------------------------------------------
static void test_robustness()
{
    using clk = std::chrono::steady_clock;
    const float nan = std::numeric_limits<float>::quiet_NaN(), inf = std::numeric_limits<float>::infinity();
    Canvas c = canvas(64, 48);
    // (1) a missing or refused menu_font.jmf: every text call draws nothing and returns 0 / ""
    Jmf none;
    CHECK(!none.ok() && none.width("Online Battle", 1.0f) == 0.0f && none.glyph('A')[4] == 0 && none.glyph('A')[2] == 0);
    CHECK(heavy_box(c, none, Box{ 0, 0, 60, 30 }, "Online Battle", 1.0f, RIGHT).empty());
    CHECK(heavy_text(c, none, 4, 30, "Rooms", 1.0f) == 0.0f && jmf_mask(none, 0, 30, "A", 1.0f, 3).empty());
    Jmf refused; Bytes junk(100, 0x41); CHECK(!jmf_parse(junk, refused) && heavy_box(c, refused, Box{ 0, 0, 60, 30 }, "x", 1.0f, LEFT).empty());
    // (9) a plane the file does not have
    Jmf two; CHECK(jmf_parse(make_jmf(2), two));
    CHECK(jmf_mask(two, 0, 30, "A", 1.0f, 3).empty() && jmf_mask(two, 0, 30, "A", 1.0f, -1).empty() && !jmf_mask(two, 0, 30, "A", 1.0f, 1).empty());
    CHECK(jmf_mask(two, nan, 30, "A", 1.0f, 0).empty() && jmf_mask(two, 0, 30, "A", inf, 0).empty());
    // (2) the comic-strip fallback with no height, or far away: returns at once
    auto t0 = clk::now();
    Canvas cs = canvas(64, 48);   // the strips below may legitimately draw (the last one covers the canvas)
    CHECK(!draw_piece(cs, nullptr, jponl::COMIC_UP, 0, 0, 64, 0));
    CHECK(!draw_piece(cs, nullptr, jponl::COMIC_DN, 0, 0, 64, -5));
    CHECK(!draw_piece(cs, nullptr, jponl::COMIC_UP, 3e6f, 0, 1e6f, 0.6f));
    CHECK(!draw_piece(c, nullptr, jponl::COMIC_UP, nan, 0, 64, 20));
    CHECK(!draw_piece(cs, nullptr, jponl::COMIC_UP, -3e6f, 0, 6e6f, 20) && cs.c[(10 * 64 + 10) * 4 + 3] > 0.9f);
    CHECKF(ms_since(t0) < 500, "strip fallbacks took %.0f ms", ms_since(t0));
    // (3) NaN, inf and huge coordinates: empty shapes, no writes out of bounds, no float-to-int overflow
    CHECK(poly_mask(Contour{ { 0, 0 }, { nan, 0 }, { 10, 10 } }).empty());
    CHECK(poly_mask(Contour{ { 0, 0 }, { inf, 0 }, { 10, 10 } }).empty());
    CHECK(para_mask(nan, 0, 10, 10).empty() && rect_mask(3e9f, 0, 10, 10).empty() && rect_mask(0, 0, 10, nan).empty());
    const Contour tri{ { 0, 0 }, { 0, 0 }, { 0, 0 } };
    CHECK(poly_mask(tri).sum() == 0.0f);
    edge_line(c, { nan, 1 }, { 10, 1 }, 2, gold_fade_ramp());
    image(c, solid(2, 2, 255, 255, 255, 255), nan, 0, 10, 10, 1.0f);
    image(cs, solid(2, 2, 255, 255, 255, 255), 0, 0, 1e-30f, 10, 1.0f);   // a sliver: at most one column, no int overflow
    CHECK(alpha_mask(solid(2, 2, 0, 0, 0, 255), nan, 0, 4, 4).empty() && alpha_mask(solid(2, 2, 0, 0, 0, 255), 0, 0, 1e-30f, 4).w <= 1);
    CHECK(blur(rect_mask(0, 0, 4, 4), nan).w == 4 && blur(rect_mask(0, 0, 4, 4), inf).sum() > 15.0f);
    Jmf f; CHECK(jmf_parse(make_jmf(), f));
    CHECK(heavy_text(c, f, nan, 30, "A", 1.0f) == 10.0f);   // the advance is still reported, nothing is drawn
    double alpha_sum = 0; for (size_t i = 3; i < c.c.size(); i += 4) alpha_sum += c.c[i];
    CHECKF(alpha_sum == 0, "broken calls drew %.1f", alpha_sum);
    // (7) sizes: a mask larger than kMaxMaskPx comes back empty instead of allocating
    CHECK(rect_mask(0, 0, 5e6f, 5e6f).empty() && para_mask(0, 0, 8192, 4096).empty() && !rect_mask(0, 0, 4096, 4096).empty());
    ShadowCache sc; CHECK(sc.para(1e6f, 1e6f, kLean, 16).empty());
    BackdropOpts huge; huge.w = 100000; huge.h = 100000;
    BackdropStats hs; CHECK(compose_backdrop(nullptr, huge, &hs).c.empty() && hs.why.find("out of range") != std::string::npos);
    // (8) shapes and pictures entirely left of / above the canvas: nothing drawn, no pointer formed out of range (checked by libc++ hardening)
    Canvas d = canvas(32, 32);
    fill(d, rect_mask(-100, -100, 20, 20), { 255, 0, 0 });
    fill(d, rect_mask(0, 0, 10, 10), { 255, 0, 0 }, 1.0f, -100, 0);
    fill(d, rect_mask(0, 0, 10, 10), { 255, 0, 0 }, 1.0f, 0, -100);
    Canvas src = canvas(8, 8); fill(src, rect_mask(0, 0, 8, 8), { 0, 255, 0 });
    blit(d, src, -100, 0); blit(d, src, 0, -100); blit(d, src, 100, 0); blit(d, src, -8, -8);
    Halftone(6, 1).draw(d, -100, 0, 50, 32, { 255, 255, 255 }, 1.0f); Halftone(6, 1).draw(d, 0, -100, 32, 50, { 255, 255, 255 }, 1.0f);
    image(d, solid(4, 4, 255, 255, 255, 255), -100, -100, 50, 50, 1.0f);
    vgrad(d, -100, 0, 50, 10, gold_ramp()); hgrad(d, 0, -100, 10, 50, gold_ramp());
    duotone(d, -100, 0, 50, 10, {}, {}, {}); darken(d, 0, -100, 10, 50, 0.5f);
    double ds = 0; for (size_t i = 3; i < d.c.size(); i += 4) ds += d.c[i];
    CHECKF(ds == 0, "off-canvas calls drew %.1f", ds);
    blit(d, src, -4, -4);   // partly on: the overlap only
    CHECK(d.c[(3 * 32 + 3) * 4 + 3] == 1.0f && d.c[(4 * 32 + 4) * 4 + 3] == 0.0f);
}

// ---- the online art loader ---------------------------------------------------------------------------------------------------------------
static void put32(Bytes& b, uint32_t v) { b.push_back(uint8_t(v >> 24)); b.push_back(uint8_t(v >> 16)); b.push_back(uint8_t(v >> 8)); b.push_back(uint8_t(v)); }
static void put16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v >> 8)); b.push_back(uint8_t(v)); }
static void tag(Bytes& b, const char* t) { b.insert(b.end(), t, t + 4); }
static void pad16(Bytes& b) { while (b.size() % 16) b.push_back(0); }
static Bytes stpk(const std::vector<std::pair<std::string, Bytes>>& es)
{
    Bytes b; tag(b, "STPK"); put32(b, 1); put32(b, uint32_t(es.size())); put32(b, 0x10);
    uint32_t off = uint32_t(0x10 + es.size() * 0x30);
    for (const auto& e : es) {
        put32(b, off); put32(b, uint32_t(e.second.size())); put32(b, 0); put32(b, 0);
        char n[32] = {}; std::memcpy(n, e.first.data(), std::min<size_t>(32, e.first.size())); b.insert(b.end(), n, n + 32);
        off += uint32_t(e.second.size());
    }
    for (const auto& e : es) b.insert(b.end(), e.second.begin(), e.second.end());
    return b;
}
static void srd_tex(Bytes& s, const char* name, int w, int h, int fmt, uint32_t off, uint32_t len)
{
    Bytes d; put32(d, 1); put16(d, 0x0300); put16(d, uint32_t(w)); put16(d, uint32_t(h)); put16(d, uint32_t(w)); d.push_back(uint8_t(fmt)); d.push_back(1); d.push_back(0); d.push_back(0);
    Bytes r; r.assign(16, 0); r[0] = 7; put32(r, 0x40000000u | off); put32(r, len); put32(r, 0x80); put32(r, 0);
    r.insert(r.end(), name, name + std::strlen(name) + 1);
    Bytes sub; tag(sub, "$RSI"); put32(sub, uint32_t(r.size())); put32(sub, 0); put32(sub, 0); sub.insert(sub.end(), r.begin(), r.end()); pad16(sub);
    tag(s, "$TXR"); put32(s, uint32_t(d.size())); put32(s, uint32_t(sub.size())); put32(s, 0); s.insert(s.end(), d.begin(), d.end()); pad16(s);
    s.insert(s.end(), sub.begin(), sub.end());
}
// Entries by "cpk|path"; anything else is missing.
class MapSource : public jponl::Source {
public:
    std::map<std::string, Bytes> e;
    int calls = 0;
    bool entry(const std::string& cpk, const std::string& path, Bytes& out, std::string& why) override
    {
        calls++;
        const auto it = e.find(cpk + "|" + path);
        if (it == e.end()) { why = path + ": not read"; return false; }
        out = it->second;
        return true;
    }
};
class ThrowSource : public jponl::Source {
public:
    bool entry(const std::string&, const std::string&, Bytes&, std::string&) override { throw std::bad_alloc(); }
};
class GarbageIo : public jmods::Io {   // every archive is the same bytes
public:
    explicit GarbageIo(Bytes d) : d_(std::move(d)) {}
    bool mod_size(const std::string&, uint64_t&) override { return false; }
    size_t mod_read(const std::string&, uint64_t, void*, size_t) override { return 0; }
    bool archive_size(const std::string&, uint64_t& n) override { n = d_.size(); return true; }
    size_t archive_read(const std::string&, uint64_t off, void* dst, size_t n) override
    {
        if (off >= d_.size()) return 0;
        const size_t k = std::min<size_t>(n, d_.size() - size_t(off));
        std::memcpy(dst, d_.data() + off, k);
        return k;
    }
private:
    Bytes d_;
};
// The common_bg group of the real layout, synthetic: comic_up_002 (DXT1 4x4), comic_dn_002 (DXT1 4x4), bg_000 (ARGB8 2x3 rows, not a power
// of two), bg_deco_000 (its pixels past the end of the .srdv: corrupt).
static void common_bg(MapSource& src)
{
    Bytes srd; tag(srd, "$CFH"); put32(srd, 0); put32(srd, 0); put32(srd, 1);
    srd_tex(srd, "comic_up_002.png", 4, 4, 0x0F, 0, 8);
    srd_tex(srd, "comic_dn_002.png", 4, 4, 0x0F, 8, 8);
    srd_tex(srd, "bg_000.png", 2, 3, 0x01, 16, 24);
    srd_tex(srd, "bg_deco_000.png", 8, 8, 0x0F, 40, 4000);
    tag(srd, "$CT0"); put32(srd, 0); put32(srd, 0); put32(srd, 0);
    Bytes v = { 0xFF, 0xFF, 0x00, 0x00, 0x00, 0x55, 0xAA, 0xFF, 0x00, 0xF8, 0x00, 0x00, 0, 0, 0, 0 };
    for (int i = 0; i < 6; i++) { v.push_back(255); v.push_back(uint8_t(40 * i)); v.push_back(100); v.push_back(200); }
    v.resize(64, 0);
    src.e["partition_op_progress_ps3.cpk|progress/bg/progress_bg_ALL_m.pak"] = stpk({ { "common_bg_ALL_m.pak", stpk({ { "common_bg.srd", srd } }) } });
    src.e["partition_op_progress_ps3.cpk|progress/bg/progress_bg_ALL_v.pak"] = stpk({ { "common_bg_ALL_v.pak", stpk({ { "common_bg.srdv", v } }) } });
}
static void test_loader()
{
    using namespace jponl;
    // names: every piece has exactly one spec, the pixel twins are right
    for (int p = 0; p < N_PIECES; p++) { int n = 0; for (const Spec& s : specs()) n += s.id == p; CHECKF(n == 1, "piece %d specs %d", p, n); }
    CHECK(v_name("progress/bg/progress_bg_ALL_m.pak") == "progress/bg/progress_bg_ALL_v.pak" && v_name("online_title_US.srd") == "online_title_US.srdv");
    CHECK(v_name("player_info_player_match_US_m.pa") == "player_info_player_match_US_v.pa");
    // one good package, a corrupt texture in it, everything else missing: 3 pieces, ONE log line naming the rest
    MapSource src;
    common_bg(src);
    std::vector<std::string> log;
    const OnlineArt a = load_online_art(src, log);
    CHECK(a.has(COMIC_UP) && a.has(COMIC_DN) && a.has(PAGE_TILE) && !a.has(BG_DECO) && a.count() == 3);
    CHECK(a.im[PAGE_TILE].w == 2 && a.im[PAGE_TILE].h == 3 && a.im[PAGE_TILE].px[3] == 255 && a.im[PAGE_TILE].px[2] == 200 && a.im[PAGE_TILE].px[4 * 5 + 0] == 200);
    CHECK(a.get(BG_DECO) == nullptr && a.get(-1) == nullptr && a.get(N_PIECES) == nullptr);
    CHECKF(log.size() == 1, "%zu lines", log.size());
    if (!log.empty()) {
        const std::string& l = log[0];
        CHECKF(l.find("3 of " + std::to_string(int(N_PIECES))) != std::string::npos && l.find("bg_deco_000.png (not decoded)") != std::string::npos &&
               l.find("progress_scene_title_ALL_m.pak") != std::string::npos && l.find("flat shapes") != std::string::npos, "%s", l.c_str());
        CHECK(l.size() < 800);
    }
    // a nested package missing inside a good top package: named by its package
    MapSource s2;
    s2.e["partition_op_progress_ps3.cpk|progress/bg/progress_bg_ALL_m.pak"] = stpk({ { "other_m.pak", stpk({}) } });
    s2.e["partition_op_progress_ps3.cpk|progress/bg/progress_bg_ALL_v.pak"] = stpk({ { "other_v.pak", stpk({}) } });
    log.clear();
    CHECK(load_online_art(s2, log).count() == 0 && log.size() == 1 && log[0].find("common_bg_ALL_m.pak: not found") != std::string::npos);
    // each top package is asked for once (m and v): no re-reads per piece
    int tops = 0; for (size_t i = 0; i < specs().size(); i++) tops += i == 0 || std::string(specs()[i].pak) != specs()[i - 1].pak || std::string(specs()[i].cpk) != specs()[i - 1].cpk;
    CHECKF(src.calls <= 2 * tops, "calls %d tops %d", src.calls, tops);
    // flipped bytes in the good packages: never a crash, always one line
    uint32_t rng = 7;
    for (int it = 0; it < 300; it++) {
        MapSource f; common_bg(f);
        for (auto& kv : f.e) for (int k = 0; k < 1 + it % 7; k++) { rng = rng * 1664525u + 1013904223u; kv.second[(rng >> 8) % kv.second.size()] ^= uint8_t(1 + (rng >> 3) % 255); }
        log.clear();
        const OnlineArt fa = load_online_art(f, log);
        CHECK(log.size() == 1 && fa.count() <= 3);
        // a flipped byte can change a size field, but never past the reader's caps, and only the pieces of that one package can appear
        for (int p = 0; p < N_PIECES; p++) if (fa.has(p)) CHECK((p == COMIC_UP || p == COMIC_DN || p == PAGE_TILE || p == BG_DECO) && fa.im[p].w <= jpart::kMaxTexDim && fa.im[p].h <= jpart::kMaxTexDim);
    }
    // a throwing source (out of memory): caught, one line, no pieces
    ThrowSource ts;
    log.clear();
    CHECK(load_online_art(ts, log).count() == 0 && log.size() == 1 && log[0].find("out of memory") != std::string::npos);
    // a Source that throws something that is not a std::exception: still caught, still one line
    class IntThrowSource : public jponl::Source {
    public:
        bool entry(const std::string&, const std::string&, Bytes&, std::string&) override { throw 42; }
    } its;
    log.clear();
    CHECK(load_online_art(its, log).count() == 0 && log.size() == 1 && log[0].find("unknown error") != std::string::npos);
    // the total read budget: with a tiny budget the good package is refused, the line says why, nothing is kept
    MapSource sb; common_bg(sb);
    log.clear();
    const OnlineArt ba = load_online_art(sb, log, 64);
    CHECK(ba.count() == 0 && log.size() == 1 && log[0].find("read budget") != std::string::npos);
    log.clear();
    const OnlineArt bb = load_online_art(sb, log, 1u << 20);   // the same package fits in 1 MB
    CHECK(bb.count() == 3 && log.size() == 1);
    // through the CPK reader: no file, garbage, a CPK header full of 0xFF
    Bytes cpk_ff = { 'C', 'P', 'K', ' ' }; cpk_ff.resize(4096, 0xFF);
    for (const Bytes& d : { Bytes(), Bytes(37, 0x5A), Bytes{ 'C', 'P', 'K', ' ' }, cpk_ff }) {
        GarbageIo io(d);
        log.clear();
        CHECK(load_online_art(io, log).count() == 0 && log.size() == 1 && log[0].find("0 of") != std::string::npos);
    }
    // the flat shapes: every piece draws without art (no crash, inside the canvas), the art when it is there
    Canvas c = canvas(200, 120);
    for (int p = 0; p < N_PIECES; p++) CHECK(!draw_piece(c, nullptr, p, 10, 10, 120, 60));
    Canvas strip = canvas(300, 40);
    draw_piece(strip, nullptr, COMIC_UP, 0, 0, 300, 40);
    float o[4]; px(strip, 150, 20, o); CHECK(o[3] > 0.9f);
    CHECK(draw_piece(strip, &a, COMIC_UP, 0, 0, 300, 40));
    draw_piece(c, nullptr, COMIC_UP, -50, -30, 400, 300);   // off the canvas: clipped
}

// ---- backdrop and cache ------------------------------------------------------------------------------------------------------------------
static Image noise(int w, int h, uint32_t seed, bool alpha_cut = false)
{
    Image im; im.w = w; im.h = h; im.px.resize(size_t(w) * h * 4);
    uint32_t r = seed;
    for (size_t i = 0; i < im.px.size(); i += 4) {
        r = r * 1664525u + 1013904223u;
        im.px[i] = uint8_t(r >> 24); im.px[i + 1] = uint8_t(r >> 16); im.px[i + 2] = uint8_t(r >> 8);
        im.px[i + 3] = alpha_cut ? uint8_t((r >> 4) & 0xFF) : 255;
    }
    return im;
}
// Synthetic art at the real pieces' sizes (for the composer and the benchmark).
static jponl::OnlineArt fake_art()
{
    using namespace jponl;
    OnlineArt a;
    struct D { int p, w, h; };
    static const D ds[] = { { COMIC_UP, 1280, 64 }, { COMIC_DN, 1280, 63 }, { PAGE_TILE, 320, 360 }, { BG_DECO, 826, 360 }, { EF_R_UP, 512, 278 },
                            { EF_R_MD, 512, 278 }, { EF_R_DN, 512, 278 }, { EF_L_UP, 512, 278 }, { EF_L_MD, 512, 278 }, { EF_L_DN, 512, 278 },
                            { SIDE_R, 512, 720 }, { BURST, 512, 256 }, { HERO_1, 1059, 354 }, { HERO_2, 1059, 354 }, { HERO_ONLINE, 1059, 354 },
                            { HERO_5, 1059, 354 }, { HERO_7, 1059, 354 }, { HERO_8, 1059, 354 }, { CHARA, 648, 344 }, { TITLE_BAR, 671, 105 },
                            { GHOST, 1024, 75 }, { TAB_0, 530, 92 }, { TAB_1, 530, 92 }, { TAB_2, 530, 92 }, { TAB_3, 530, 92 }, { ROOM_0, 500, 130 },
                            { ROOM_1, 500, 130 }, { ROOM_2, 500, 130 }, { ROOM_3, 500, 130 }, { ROOM_4, 500, 130 }, { ROOM_5, 500, 130 },
                            { HOST, 160, 55 }, { SIGNAL_PL, 64, 32 }, { SIGNAL_0, 16, 32 }, { SIGNAL_1, 16, 32 }, { SIGNAL_2, 16, 32 },
                            { SIGNAL_3, 16, 32 }, { SIGNAL_4, 16, 32 }, { PERSON_ON, 32, 30 }, { PERSON_OFF, 32, 30 }, { PERSON_L_ON, 32, 40 },
                            { PERSON_L_OFF, 32, 40 }, { ARROW, 32, 32 }, { PAD_L1, 64, 64 }, { PAD_R1, 64, 64 }, { LEGEND_L, 32, 42 },
                            { LEGEND_M, 32, 42 }, { LEGEND_R, 32, 42 }, { PAD_TRIANGLE, 64, 64 }, { PAD_SQUARE, 64, 64 }, { PAD_START, 128, 64 },
                            { HERO_6, 1059, 354 }, { PLAYER_ICON_0, 44, 44 }, { PLAYER_ICON_1, 44, 44 }, { PLAYER_ICON_2, 44, 44 }, { PLAYER_ICON_3, 44, 44 },
                            { PAD_CROSS, 64, 64 }, { PAD_CIRCLE, 64, 64 } };
    for (const D& d : ds) a.im[d.p] = noise(d.w, d.h, uint32_t(d.p * 977 + 13), d.p == TITLE_BAR || d.p == COMIC_UP || d.p == COMIC_DN);
    return a;
}
static float lum(const Canvas& c, int x, int y) { float o[4]; px(c, x, y, o); return luma(o[0], o[1], o[2]); }
// ---- the backdrop cache: snapshots, art key, non-blocking close, failures, threads ----------------------------------------------------------
static void test_cache(std::shared_ptr<const jponl::OnlineArt> art)
{
    BackdropOpts o; o.w = 640; o.h = 360;
    // one compose per page open; the snapshot outlives close(); the float canvas is freed unless asked for
    {
        BackdropCache bc;
        bc.compose_now(art, o);
        bc.compose_now(art, o);
        const auto pg = bc.page();
        CHECK(bc.composes() == 1 && bc.ready() && pg && pg->pic.size() == size_t(640) * 360 * 4 && pg->w == 640 && pg->canvas.c.empty());
        bc.close();
        CHECK(!bc.ready() && !bc.page() && !bc.open() && pg->pic.size() == size_t(640) * 360 * 4 && pg->pic[3] == 255);
        BackdropOpts k = o; k.keep_canvas = true;
        bc.compose_now(art, k);
        CHECK(bc.page() && bc.page()->canvas.w == 640 && bc.page()->canvas.c.size() == size_t(640) * 360 * 4);
    }
    // on a worker: the same key starts once; a new art pointer (art loaded after the page opened) composes again
    BackdropCache bc;
    std::atomic<int> setups{ 0 };
    std::atomic<bool> other_thread{ false };
    const auto main_id = std::this_thread::get_id();
    bc.set_worker_setup([&] { setups++; if (std::this_thread::get_id() != main_id) other_thread = true; });
    BackdropOpts o2 = o; o2.w = 320; o2.h = 180;
    bc.start(art, o2);
    bc.start(art, o2);
    CHECK(bc.composes() == 1 && bc.open());
    CHECK(bc.wait(20000) && bc.page()->pic.size() == size_t(320) * 180 * 4 && bc.page()->st.cells_art == 12);
    CHECK(setups == 1 && other_thread);   // the setup hook (the port lowers the priority there) ran on the worker
    bc.start(nullptr, o2);                 // no art yet...
    CHECK(bc.wait(20000) && bc.page()->st.cells_flat == 12 && bc.composes() == 2);
    bc.start(art, o2);                     // ...then the art arrives: a new key
    CHECK(bc.wait(20000) && bc.page()->st.cells_art == 12 && bc.composes() == 3);
    // close() never waits: the worker is cancelled and reaped later; the art it reads stays alive through its own reference
    {
        BackdropOpts big; big.w = 1920; big.h = 1080;
        auto mine = std::make_shared<const jponl::OnlineArt>(fake_art());
        std::atomic<bool> began{ false };
        bc.set_worker_setup([&] { began = true; });
        bc.start(mine, big);
        for (int i = 0; i < 5000 && !began; i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        std::this_thread::sleep_for(std::chrono::milliseconds(3));   // mid-compose
        mine.reset();                                                  // the caller drops its art: the worker still holds it
        const auto t0 = std::chrono::steady_clock::now();
        bc.close();
        const double ms = ms_since(t0);
        CHECKF(ms < 20, "close took %.2f ms", ms);   // only an atomic store and a hand-over (was a join)
        CHECK(!bc.ready() && !bc.page());
        for (int i = 0; i < 5000 && bc.reaping(); i++) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); bc.poll(); }
        CHECK(bc.reaping() == 0);
        bc.set_worker_setup(nullptr);
    }
    // reopened and destroyed mid-compose, many times (run under ASan too: no worker may touch freed art or a freed job)
    for (int round = 0; round < 20; round++) {
        BackdropCache t;
        auto mine = std::make_shared<const jponl::OnlineArt>(fake_art());
        BackdropOpts big; big.w = 1280 + 64 * (round % 3); big.h = 720;
        t.start(mine, big);
        if (round % 2) { BackdropOpts other = big; other.tone = TONE_DUOTONE; t.start(mine, other); }   // reopen with new options
        mine.reset();
        if (round == 19) CHECK(t.wait(20000));
    }   // destroyed here, worker possibly still running: the destructor cancels and joins
    // a cancelled compose says so (st is written), and stops at once
    {
        BackdropOpts big; big.w = 1920; big.h = 1080;
        std::atomic<bool> stop{ true };
        BackdropStats cs; cs.cells_art = 777;
        compose_backdrop(art.get(), big, &cs, &stop);
        CHECK(cs.cancelled && cs.cells_art == 0 && cs.ms < 50);
        std::atomic<bool> later{ false };
        BackdropStats ls; ls.cells_art = 777;
        std::thread th([&] { compose_backdrop(art.get(), big, &ls, &later); });
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        later = true;
        th.join();
        CHECKF(ls.cancelled && ls.cells_art >= 0 && ls.cells_art < 12, "cancelled %d after %d panels", int(ls.cancelled), ls.cells_art);
    }
    // failures: options out of range, a thread the system refused; one log line each, then a retry works
    {
        BackdropCache f;
        BackdropOpts bad; bad.w = 100000; bad.h = 100000;
        f.compose_now(art, bad);
        CHECK(f.failed() && !f.ready() && !f.open() && f.why().find("out of range") != std::string::npos);
        const std::string l1 = f.log_once(), l2 = f.log_once();
        CHECK(l1.find("online page backdrop") != std::string::npos && l2.empty());
        f.start(art, bad);   // the same on the worker
        CHECK(!f.wait(20000) && f.failed() && !f.log_once().empty());
        f.set_spawn([](std::function<void()>) -> std::thread { throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again)); });
        f.start(art, o2);
        CHECK(f.failed() && !f.open() && f.why().find("no worker thread") != std::string::npos && !f.log_once().empty());
        f.set_spawn([](std::function<void()> fn) { return std::thread(std::move(fn)); });
        f.start(art, o2);
        CHECK(f.wait(20000) && f.page() && f.log_once().empty());
        BackdropOpts zero; zero.w = 0; zero.h = 720;
        BackdropStats zs;
        CHECK(compose_backdrop(nullptr, zero, &zs).c.empty() && !zs.why.empty());
    }
}

static void test_backdrop()
{
    const jponl::OnlineArt art = fake_art();
    CHECK(art.count() == jponl::N_PIECES);
    CHECK(page_cells().size() == 12);
    // every panel's corners lean: the left and right sides of a cell follow 0.12
    for (const Cell& c : page_cells()) CHECK(near((c.pts[0].x - c.pts[3].x) / (c.pts[3].y - c.pts[0].y), kLean, 0.002f));
    // no art: flat panels, opaque everywhere, gutters are paper, strips drawn
    BackdropStats st;
    BackdropOpts o; o.w = 640; o.h = 360;
    const Canvas flat = compose_backdrop(nullptr, o, &st);
    CHECK(st.cells_flat == 12 && st.cells_art == 0);
    bool opaque = true;
    for (int i = 0; i < flat.w * flat.h; i++) opaque = opaque && flat.c[size_t(i) * 4 + 3] > 0.999f;
    CHECK(opaque);
    // the gutter between tier 0 and 1 crosses x = 960 at y = 250 (design): paper there; the border grey a little inside the panel
    const float s = 360 / 1080.0f;
    CHECKF(lum(flat, 320, int(250 * s)) > 200, "gutter lum %.0f", lum(flat, 320, int(250 * s)));
    float o4[4]; px(flat, 320, 5, o4); CHECK(o4[3] > 0.99f);   // under the top strip
    // with art: the panels take the page greys (round 2: ink between a2a2a8 and ececee, minus the screentone)
    const Canvas page = compose_backdrop(&art, o, &st);
    CHECK(st.cells_art == 12 && st.cells_flat == 0);
    int in = 0, n = 0;
    for (int y = int(320 * s); y < int(560 * s); y += 3)
        for (int x = int(400 * s); x < int(760 * s); x += 3) { const float l = lum(page, x, y); n++; in += l >= 120 && l <= 240; }
    CHECKF(in > n * 95 / 100, "%d of %d pixels in the page greys", in, n);
    // tones of the other two treatments: much darker
    for (int t : { TONE_DUOTONE, TONE_DIMMED }) {
        BackdropOpts d = o; d.tone = t;
        const Canvas dk = compose_backdrop(&art, d, &st);
        CHECK(lum(dk, 320, 180) < 120 && st.cells_art == 12);
    }
    // ultrawide: the page reaches both sides
    BackdropOpts uw; uw.w = 1280; uw.h = 270;
    const Canvas wide = compose_backdrop(nullptr, uw, &st);
    CHECK(lum(wide, 2, 135) > 100 && lum(wide, 1277, 135) > 100);
    test_cache(std::make_shared<const jponl::OnlineArt>(art));
    // plate and sweep: drawn inside their boxes (plus shadow and glow), the cache keeps one shadow per size
    Canvas c = canvas(400, 240);
    ShadowCache sc;
    plate(c, sc, 40, 40, 300, 150, 0.5f);
    plate(c, sc, 40, 40, 300, 150, 0.5f);
    CHECK(sc.builds() == 2);   // the plate's shadow and its corner fade, built once
    px(c, 190, 110, o4); CHECK(o4[3] > 0.9f && o4[0] < 60);    // the glass: dark
    px(c, 190, 189, o4); CHECKF(o4[0] > 150 && o4[1] > 90 && o4[2] < 60, "foot %.0f %.0f %.0f", o4[0], o4[1], o4[2]);   // the gold foot line
    sweep(c, sc, 60, 70, 200, 30, 0.5f);
    px(c, 70, 85, o4); CHECK(o4[0] > 240 && o4[1] > 220);     // white-hot at the left
}

// ---- benchmark -----------------------------------------------------------------------------------------------------------------------
struct Bench { double backdrop = 0, panels = 0, straight = 0, focus = 0, focus_cached = 0; };
static Bench bench_once(const jponl::OnlineArt* art, const Jmf& f, int W, int H)
{
    using namespace jponl;
    using clk = std::chrono::steady_clock;
    Bench b;
    BackdropOpts o; o.w = W; o.h = H;
    auto t0 = clk::now();
    Canvas page = compose_backdrop(art, o);
    b.backdrop = ms_since(t0);
    // the panels of the Online hub (layout A), in design px scaled by s
    const float s = float(H) / 1080.0f;
    ShadowCache sc;
    t0 = clk::now();
    Canvas c = canvas(W, H);
    blit(c, page, 0, 0);
    const Clip cl = clip_of(c);
    // title slab with its shadow, gold heavy title
    const Image* slab = art ? art->get(TITLE_BAR) : nullptr;
    if (slab) shadow(c, blur(alpha_mask(*slab, -30 * s, 84 * s, 1060 * s, 128 * s, cl), 12 * s), 8 * s, 10 * s, { 0, 0, 0 }, 0.6f);
    draw_piece(c, art, TITLE_BAR, -30 * s, 84 * s, 1060 * s, 128 * s);
    heavy_text(c, f, 118 * s, 170 * s, "Online Battle", 64.0f / 21 * s, gold_title());
    // badge
    plate(c, sc, 1560 * s, 112 * s, 296 * s, 52 * s, s);
    heavy_text(c, f, 1600 * s, 150 * s, "Rollback On", 30.0f / 21 * s, HeavyStyle());
    // the list plate with 8 stair-step rows and the sweep, the detail plate with hero art and chips
    plate(c, sc, 40 * s, 236 * s, 760 * s, 532 * s, s);
    plate(c, sc, 840 * s, 236 * s, 1040 * s, 532 * s, s);
    for (int i = 0; i < 8; i++) {
        const float y = 270 * s + i * 62 * s, x = 90 * s + i * 18 * s;
        if (i == 2) sweep(c, sc, x - 30 * s, y, 600 * s, 52 * s, s);
        HeavyStyle hs; hs.fill = Ramp::flat(i == 2 ? kInk : Rgba{ 236, 236, 240 }); hs.rim.a = i == 2 ? 0.0f : 1.0f;
        heavy_text(c, f, x, y + 40 * s, "Quick Play", 40.0f / 21 * s, hs);
    }
    Mask win = para_mask(1360 * s, 260 * s, 500 * s, 300 * s, kLean, cl);
    for (int x = 0; x < win.w; x++) { const float k = std::clamp(float(x) / (0.5f * win.w), 0.0f, 1.0f); for (int y = 0; y < win.h; y++) win.a[size_t(y) * win.w + x] *= k; }
    if (art && art->has(HERO_ONLINE)) image(c, art->im[HERO_ONLINE], 1360 * s, 260 * s, 500 * s, 300 * s, 0.8f, Tint(), &win);
    for (int i = 0; i < 3; i++) {
        const float x = 880 * s + i * 150 * s, y = 690 * s;
        fill_vgrad(c, para_mask(x, y, 130 * s, 28 * s, kLean, cl), Ramp{ { 0.0f, { 255, 222, 90 } }, { 1.0f, { 222, 152, 22 } } }, y, y + 28 * s);
        HeavyStyle cs; cs.fill = Ramp::flat({ 24, 16, 4 }); cs.rim.a = 0;
        heavy_box(c, f, Box{ x + 10 * s, y, 110 * s, 28 * s }, "ROLLBACK", 17.0f / 21 * s, CENTER, cs);
    }
    // help band and legend
    fill(c, rect_mask(0, 792 * s, float(W), 88 * s, cl), { 22, 22, 26, 236 / 255.0f });
    Halftone(std::max(3, int(6 * s)), 1.0f * s).draw(c, 0, int(792 * s), W, int(88 * s), { 255, 255, 255 }, 14 / 255.0f);
    edge_line(c, { 0, 793 * s }, { float(W), 793 * s }, 3 * s, Ramp{ { 0.0f, { kGold.r, kGold.g, kGold.b, 0 } }, { 0.15f, kGold }, { 0.85f, kGold }, { 1.0f, { kGold.r, kGold.g, kGold.b, 0 } } });
    draw_piece(c, art, GHOST, float(W) - 1240 * s, 800 * s, 1180 * s, 86 * s, 0.3f);
    draw_piece(c, art, LEGEND_L, 150 * s, 902 * s, 46 * s, 60 * s);
    draw_piece(c, art, LEGEND_M, 196 * s, 902 * s, 1528 * s, 60 * s);
    draw_piece(c, art, LEGEND_R, 1724 * s, 902 * s, 46 * s, 60 * s);
    for (int i = 0; i < 4; i++) draw_piece(c, art, PAD_TRIANGLE + (i % 3), 220 * s + i * 260 * s, 912 * s, 40 * s, 40 * s);
    heavy_box(c, f, Box{ 1300 * s, 902 * s, 420 * s, 60 * s }, "v0.7.0 test14", 24.0f / 21 * s, RIGHT, HeavyStyle());
    b.panels = ms_since(t0);
    t0 = clk::now();
    std::vector<uint8_t> out;
    c.straight(out);
    b.straight = ms_since(t0);
    // a focus move: the list plate repainted over the cached page (its rectangle only), then the straight copy of that rectangle
    t0 = clk::now();
    const int fx = 0, fy = int(220 * s), fw = int(820 * s), fh = int(580 * s);
    Canvas part = canvas(fw, fh);
    for (int y = 0; y < fh; y++) std::copy(&page.c[(size_t(fy + y) * W + fx) * 4], &page.c[(size_t(fy + y) * W + fx + fw) * 4], &part.c[size_t(y) * fw * 4]);
    plate(part, sc, 40 * s, 16 * s, 760 * s, 532 * s, s);
    for (int i = 0; i < 8; i++) {
        const float y = 50 * s + i * 62 * s, x = 90 * s + i * 18 * s;
        if (i == 3) sweep(part, sc, x - 30 * s, y, 600 * s, 52 * s, s);
        heavy_text(part, f, x, y + 40 * s, "Quick Play", 40.0f / 21 * s, HeavyStyle());
    }
    part.straight(out);
    b.focus = ms_since(t0);
    // the same move when the page keeps its static layer (backdrop + plates, composed at page open): copy the rectangle back, draw the
    // sweep and the 8 labels, convert it
    Canvas statics = canvas(W, H);
    blit(statics, page, 0, 0);
    plate(statics, sc, 40 * s, 236 * s, 760 * s, 532 * s, s);
    t0 = clk::now();
    for (int y = 0; y < fh; y++) std::copy(&statics.c[(size_t(fy + y) * W + fx) * 4], &statics.c[(size_t(fy + y) * W + fx + fw) * 4], &part.c[size_t(y) * fw * 4]);
    for (int i = 0; i < 8; i++) {
        const float y = 50 * s + i * 62 * s, x = 90 * s + i * 18 * s;
        if (i == 4) sweep(part, sc, x - 30 * s, y, 600 * s, 52 * s, s);
        heavy_text(part, f, x, y + 40 * s, "Quick Play", 40.0f / 21 * s, HeavyStyle());
    }
    part.straight(out);
    b.focus_cached = ms_since(t0);
    return b;
}
static void benchmark(const jponl::OnlineArt* art, const char* label)
{
    Jmf f;
    jmf_parse(make_jmf(6, 40, 52, 34, 21), f);   // the real atlas's cell sizes (menu_font_art.py: cell 52 px, baseline 34, cap 21)
    for (const auto& [W, H] : { std::pair<int, int>{ 1280, 720 }, { 1920, 1080 } }) {
        std::vector<Bench> rs;
        for (int i = 0; i < 3; i++) rs.push_back(bench_once(art, f, W, H));
        auto med = [&](double Bench::*m) { std::vector<double> v; for (const Bench& b : rs) v.push_back(b.*m); std::sort(v.begin(), v.end()); return v[1]; };
        const double bd = med(&Bench::backdrop), pn = med(&Bench::panels), sg = med(&Bench::straight), fc = med(&Bench::focus), fk = med(&Bench::focus_cached);
        std::printf("bench %-9s %4dx%-4d backdrop %5.1f  panels %5.1f  to RGBA8 %4.1f  page open total %6.1f ms | focus move: plate redrawn %4.1f, cached plate %4.1f ms (median of 3)\n",
                    label, W, H, bd, pn, sg, bd + pn + sg, fc, fk);
        CHECKF(bd + pn + sg < 3000, "page total %.0f ms", bd + pn + sg);   // a regression guard only; the budget is in the report
        Canvas full = compose_backdrop(art, BackdropOpts{ W, H, TONE_PAGE, true });
        const auto t0 = std::chrono::steady_clock::now();
        const Canvas dim = blur_canvas(full, 12);
        const double fl = ms_since(t0);
        const auto t1 = std::chrono::steady_clock::now();
        std::vector<uint8_t> rgba;
        blur_rgba(full, 12, rgba, 0.35f);
        std::printf("bench %-9s %4dx%-4d dialog backdrop blur (sigma 12, worked at 1/4 size): to RGBA8, dimmed %5.1f ms; to a float canvas %5.1f ms\n", label, W, H,
                    ms_since(t1), fl);
        CHECK(dim.w == W && dim.h == H && rgba.size() == size_t(W) * H * 4);
    }
}

// ---- desk ----------------------------------------------------------------------------------------------------------------------------
static int desk(const char* data)
{
    jpart::DirIo io(data);
    std::vector<std::string> log;
    const auto t0 = std::chrono::steady_clock::now();
    const jponl::OnlineArt a = jponl::load_online_art(io, log);
    const double ms = ms_since(t0);
    for (const std::string& l : log) std::printf("%s\n", l.c_str());
    std::printf("read in %.0f ms, %zu KB of pictures in memory\n", ms, a.bytes() / 1024);
    for (int p = 0; p < jponl::N_PIECES; p++) std::printf("  %-22s %s %dx%d\n", jponl::piece_name(p), a.has(p) ? "ok  " : "MISS", a.im[p].w, a.im[p].h);
    BackdropStats st;
    for (int h : { 720, 1080 }) {
        BackdropOpts o; o.w = h * 16 / 9; o.h = h;
        compose_backdrop(&a, o, &st);
        std::printf("backdrop %dx%d: %.1f ms (cells %.1f, of which tone %.1f; strips %.1f), %d panels with art\n", o.w, o.h, st.ms, st.ms_cells, st.ms_tone, st.ms_strips, st.cells_art);
    }
    benchmark(&a, "disc art");
    return 0;
}

int main(int argc, char** argv)
{
    std::setvbuf(stdout, nullptr, _IONBF, 0);   // progress shows even if a check crashes
    if (argc >= 3 && !std::strcmp(argv[1], "--data")) return desk(argv[2]);
    test_shapes(); test_gradients(); test_shadow(); test_halftone(); test_pictures(); test_text(); test_robustness(); test_loader(); test_backdrop();
    const jponl::OnlineArt art = fake_art();
    benchmark(&art, "synthetic");
    benchmark(nullptr, "no art");
    if (fails) { std::printf("ui_skin_test: %d FAILED\n", fails); return 1; }
    std::printf("ui_skin_test: all passed\n");
    return 0;
}
