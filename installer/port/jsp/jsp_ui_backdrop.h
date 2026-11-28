// ENHANCEMENT (online menu drawing groundwork; nothing calls it yet): the round-2 online pages' static frame, built from the primitives
// of jsp_ui_draw.h and the game's art (jsp_online_art.h), each with a flat fallback when a piece is missing.
//   draw_piece        one piece of the game's art stretched into a rect, or its flat shape (the clean previews' placeholders)
//   compose_backdrop  the manga page (round 2's chosen backdrop, frame.backdrop("page")): 12 panels on 3 tiers with staggered gutters on
//                     the one lean, each panel's art toned to the page greys inside a grey border, screentone over all, and the yellow
//                     comic strips at the top and bottom. The other two treatments of round 2 (black-gold duotone, the art's own colours
//                     dimmed) are there for comparison. Static: it is composed once per page open and blitted; nothing is repainted per frame.
//   BackdropCache     holds the composed page while the page is open; start() composes it on a worker thread (the page shows its flat
//                     paper colour until ready()), close() lets it go without waiting
//   plate / sweep     the dark slanted plate (shadow, black rim, glass ramp, corner halftone, rims, gold foot line) and the gold focus
//                     sweep (glow, white-hot ramp, highlight, hairlines), with their blurred masks kept in a ShadowCache
// Layout space: the design's 1920 x 1080; every size is scaled by s = canvas height / 1080 and the 16:9 box is centred (ultrawide: only
// the page and the strips reach the sides). Header only and pure; host-tested and benchmarked by installer/tools/ui_skin_test.cpp.
//
// Threads. Nothing here may run on the render (present) thread: the overlay's jsp_overlay_begin ... end must stay short. Measured on one
// PC (ui_skin_test benchmark): a page open is 80-100 ms at 1280x720 and 165-190 ms at 1920x1080 (backdrop on the cache's worker, panels
// and the RGBA conversion on the page's own thread or a worker), a focus move over cached plates 3-4 ms / 8-10 ms, the dialog blur
// (blur_rgba, dimmed, straight to RGBA8) 15-16 ms at 1080p. The page's thread composes, then hands finished RGBA to the overlay with one blit.
// Memory. A composed page keeps its RGBA picture (4 B/px: 3.7 MB at 720p, 8.3 MB at 1080p); the float canvas (16 B/px) is kept only with
// BackdropOpts::keep_canvas (for blur_canvas behind a dialog), else freed once converted. A page is at most kMaxPagePx pixels (4K UHD).
#ifndef JSP_UI_BACKDROP_H
#define JSP_UI_BACKDROP_H

#include "jsp_online_art.h"
#include "jsp_ui_text.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace jpui {

using jponl::OnlineArt;

// ---- pieces ----------------------------------------------------------------------------------------------------------------------------
// Piece p of the art stretched onto (x, y, w, h), or its flat shape. Returns true when the game's art was drawn. Pieces with no flat shape
// (the page art, hero pictures, the burst, the ghost word) draw nothing: the page keeps its glass or paper there.
inline bool draw_piece(Canvas& c, const OnlineArt* a, int p, float x, float y, float w, float h, float alpha = 1.0f, const Tint& t = Tint())
{
    using namespace jponl;
    if (!finite_all({ x, y, w, h }) || !(w > 0) || !(h > 0)) return false;   // a zero, negative or broken size draws nothing
    if (a && a->has(p)) { image(c, a->im[p], x, y, w, h, alpha, t); return true; }
    const Clip cl = clip_of(c);
    switch (p) {
    case COMIC_UP: case COMIC_DN: {   // a gold band with black edges and black diagonal cuts
        const float e = std::max(1.0f, h * 5.0f / 64.0f);
        fill(c, rect_mask(x, y + e, w, h - 2 * e, cl), { 214, 172, 30 }, alpha);
        fill(c, rect_mask(x, y, w, e, cl), { 20, 20, 20 }, alpha);
        fill(c, rect_mask(x, y + h - e, w, e, cl), { 20, 20, 20 }, alpha);
        if (h < 1.0f) return false;   // too thin for cuts
        const float step = h * 150.0f / 64.0f, x0 = x - step / 4;
        // a whole number of cuts, and only those that can touch the canvas (never a float loop that a large x cannot advance)
        const int i0 = std::max(0, int(std::floor((-x0 - 2 * h) / step))), i1 = int(std::min<double>(std::ceil((std::min(x + w, float(c.w)) - x0) / step), i0 + 4096.0));
        for (int i = i0; i < i1; i++) fill(c, para_mask(x0 + float(i) * step, y, h * 0.4f, h, 0.22f, cl), { 20, 20, 20 }, alpha);
        return false;
    }
    case TITLE_BAR:
        fill(c, poly_mask(Contour{ { x, y + h * 0.12f }, { x + w * 0.9f, y + h * 0.12f }, { x + w, y + h * 0.05f }, { x + w * 0.86f, y + h * 0.88f }, { x, y + h * 0.88f } }, cl),
             { 18, 18, 20, 250 / 255.0f }, alpha);
        return false;
    case TAB_0: case TAB_1: case TAB_2: case TAB_3: case HOST: {
        const bool on = p == TAB_2 || p == TAB_3 || p == HOST;
        fill(c, poly_mask(Contour{ { x + w * 0.06f, y + h * 0.2f }, { x + w, y + h * 0.2f }, { x + w * 0.94f, y + h * 0.8f }, { x, y + h * 0.8f } }, cl),
             on ? Rgba{ 246, 200, 40 } : Rgba{ 14, 14, 16 }, alpha);
        return false;
    }
    case ROOM_0: case ROOM_1: case ROOM_2: case ROOM_3: case ROOM_4: case ROOM_5:
        fill(c, para_mask(x, y + h * 0.1f, w, h * 0.8f, kLean, cl), { 28, 28, 32, 0.94f }, alpha);
        return false;
    case PERSON_ON: case PERSON_OFF: case PERSON_L_ON: case PERSON_L_OFF: {   // head and body; tint colours it (gold / grey)
        const Rgba col = p == PERSON_ON || p == PERSON_L_ON ? Rgba{ 240, 240, 244 } : Rgba{ 140, 140, 146 };
        fill(c, poly_mask(ellipse(x + w / 2, y + h * 0.2f, w * 0.2f, h * 0.2f), cl), col, alpha);
        fill(c, rect_mask(x + w * 0.2f, y + h * 0.45f, w * 0.6f, h * 0.55f, cl), col, alpha);
        return false;
    }
    case SIGNAL_0: case SIGNAL_1: case SIGNAL_2: case SIGNAL_3: case SIGNAL_4:
        fill(c, rect_mask(x + w * 0.2f, y, w * 0.6f, h, cl), { 250, 206, 52 }, alpha);
        return false;
    case SIGNAL_PL: case LEGEND_L: case LEGEND_M: case LEGEND_R:
        fill(c, rect_mask(x, y, w, h, cl), { 30, 30, 34 }, alpha);
        fill(c, rect_mask(x, y + 1, w, 2, cl), { 180, 150, 60 }, alpha);
        fill(c, rect_mask(x, y + h - 3, w, 2, cl), { 180, 150, 60 }, alpha);
        return false;
    case ARROW:
        fill(c, poly_mask(Contour{ { x + w * 0.2f, y + h * 0.5f }, { x + w * 0.8f, y + h * 0.15f }, { x + w * 0.8f, y + h * 0.85f } }, cl), { 246, 200, 40 }, alpha);
        return false;
    case PAD_L1: case PAD_R1: case PAD_TRIANGLE: case PAD_SQUARE: case PAD_START: {
        const Contour e = ellipse(x + w / 2, y + h / 2, w / 2 - 1, h / 2 - 1);
        fill(c, poly_mask(e, cl), { 40, 40, 46 }, alpha);
        rim(c, e, 2.0f, { 200, 200, 200 }, alpha);
        return false;
    }
    default: return false;
    }
}

// ---- the manga page ------------------------------------------------------------------------------------------------------------------
enum PageTone { TONE_PAGE, TONE_DUOTONE, TONE_DIMMED };
inline constexpr int64_t kMaxPagePx = int64_t(3840) * 2160;   // the largest page composed (4K UHD); larger options are refused
struct BackdropOpts {
    int w = 1280, h = 720;
    int tone = TONE_PAGE;
    bool strips = true;
    bool keep_canvas = false;   // keep the float canvas too (16 B/px) for blur_canvas; else only the RGBA picture is kept
    bool operator==(const BackdropOpts& o) const { return w == o.w && h == o.h && tone == o.tone && strips == o.strips && keep_canvas == o.keep_canvas; }
    bool valid() const { return w > 0 && h > 0 && int64_t(w) * h <= kMaxPagePx; }
};
struct BackdropStats {
    double ms = 0, ms_cells = 0, ms_tone = 0, ms_strips = 0;
    int cells_art = 0, cells_flat = 0;
    bool cancelled = false;   // stopped by its cancel flag: the canvas is unfinished
    std::string why;          // why there is no page (options out of range), "" otherwise
};

struct Cell { Contour pts; int tex; float box[4]; bool flip; };
// The 12 panels in design space (frame.TIERS / frame.CELLS): 3 tiers, each with a tilted bottom gutter and 3 vertical gutters on the lean.
inline std::vector<Cell> page_cells()
{
    using namespace jponl;
    struct Tier { float y0, y1, tilt; float xs[3]; };
    static const Tier tiers[3] = { { -40, 250, -0.035f, { 520, 1130, 1560 } }, { 250, 640, 0.03f, { 300, 820, 1420 } }, { 640, 1120, 0.0f, { 610, 1050, 1640 } } };
    struct Art { int tex; float box[4]; bool flip; };
    static const Art arts[12] = {
        { EF_R_UP, { 0.12f, 0.10f, 0.88f, 0.90f }, false }, { BG_DECO, { 0.00f, 0.00f, 0.42f, 0.62f }, false },
        { BURST, { 0.10f, 0.05f, 0.90f, 0.95f }, false }, { EF_L_UP, { 0.10f, 0.12f, 0.90f, 0.85f }, true },
        { EF_L_DN, { 0.10f, 0.10f, 0.85f, 0.90f }, false }, { EF_R_DN, { 0.12f, 0.10f, 0.90f, 0.90f }, false },
        { BG_DECO, { 0.40f, 0.00f, 1.00f, 1.00f }, false }, { EF_L_MD, { 0.05f, 0.08f, 0.80f, 0.92f }, true },
        { EF_R_MD, { 0.10f, 0.10f, 0.90f, 0.90f }, false }, { SIDE_R, { 0.05f, 0.30f, 0.95f, 0.75f }, false },
        { EF_R_UP, { 0.10f, 0.10f, 0.90f, 0.90f }, true }, { BG_DECO, { 0.00f, 0.35f, 0.50f, 1.00f }, true },
    };
    std::vector<Cell> out;
    for (int j = 0; j < 3; j++) {
        const Tier& T = tiers[j];
        const float ymid = (T.y0 + T.y1) / 2, prev = j ? tiers[j - 1].tilt : 0.0f;
        auto vx = [&](float x0, float y) { return x0 + kLean * (ymid - y); };
        auto ytop = [&](float x) { return T.y0 + prev * (x - 960); };
        auto ybot = [&](float x) { return T.y1 + T.tilt * (x - 960); };
        auto corner = [&](float x0, bool top) {
            float y = top ? ytop(x0) : ybot(x0);
            for (int k = 0; k < 4; k++) y = top ? ytop(vx(x0, y)) : ybot(vx(x0, y));
            return Pt{ vx(x0, y), y };
        };
        const float bounds[5] = { -400, T.xs[0], T.xs[1], T.xs[2], 1920 + 400 };
        for (int i = 0; i < 4; i++) {
            const Art& A = arts[j * 4 + i];
            Cell c{ { corner(bounds[i], true), corner(bounds[i + 1], true), corner(bounds[i + 1], false), corner(bounds[i], false) }, A.tex,
                    { A.box[0], A.box[1], A.box[2], A.box[3] }, A.flip };
            out.push_back(c);
        }
    }
    return out;
}

inline double ms_since(std::chrono::steady_clock::time_point t)
{
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
}

// Premultiplied float canvas -> straight RGBA8 (as Canvas::straight), in bands of rows so a cancel is seen within a band.
inline bool to_rgba(const Canvas& c, std::vector<uint8_t>& out, const std::atomic<bool>* cancel = nullptr)
{
    out.resize(size_t(c.w) * size_t(c.h) * 4);
    for (int y0 = 0; y0 < c.h; y0 += 64) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return false;
        const size_t e = size_t(std::min(c.h, y0 + 64)) * c.w;
        for (size_t i = size_t(y0) * c.w; i < e; i++) {
            const float a = c.c[i * 4 + 3];
            for (int k = 0; k < 3; k++) out[i * 4 + k] = uint8_t(std::clamp(a > 0 ? c.c[i * 4 + k] / a : 0.0f, 0.0f, 1.0f) * 255.0f + 0.5f);
            out[i * 4 + 3] = uint8_t(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    }
    return true;
}

// The page, w x h, premultiplied. Without art every panel is a flat tone in its border (still a manga page: gutters, screentone, strips).
// `cancel` (optional) is polled between panels and every 64 rows of the full-page passes; once set, the compose stops (st->cancelled) and
// returns an unfinished canvas. Options out of range (BackdropOpts::valid) give an empty canvas and st->why. `st` is always written.
inline Canvas compose_backdrop(const OnlineArt* art, const BackdropOpts& o, BackdropStats* st = nullptr, const std::atomic<bool>* cancel = nullptr)
{
    using namespace jponl;
    auto stop = [cancel] { return cancel && cancel->load(std::memory_order_relaxed); };
    const auto t0 = std::chrono::steady_clock::now();
    BackdropStats S;
    Canvas c;
    auto done = [&](bool cancelled) { S.cancelled = cancelled; S.ms = ms_since(t0); if (st) *st = S; return std::move(c); };
    if (!o.valid()) { S.why = "page size " + std::to_string(o.w) + "x" + std::to_string(o.h) + " out of range"; return done(false); }
    c.make(o.w, o.h);
    const float s = float(c.h) / 1080.0f, ox = (float(c.w) - 1920.0f * s) / 2;
    const Clip cl = clip_of(c);
    struct Look { Rgba paper, border, dark, mid, light, dots; float dots_a; };
    static const Look looks[3] = {
        { { 233, 233, 235 }, { 138, 138, 144 }, { 162, 162, 168 }, { 207, 207, 211 }, { 236, 236, 238 }, { 150, 150, 156 }, 60 / 255.0f },
        { { 10, 10, 12 }, { 0, 0, 0 }, { 8, 8, 10 }, { 42, 36, 16 }, { 110, 86, 24 }, { 255, 220, 120 }, 16 / 255.0f },
        { { 8, 8, 9 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 }, { 255, 220, 120 }, 16 / 255.0f },
    };
    const Look& L = looks[std::clamp(o.tone, 0, 2)];
    {   // paper, written directly (no full-page mask)
        const float pr = L.paper.r / 255.0f, pg = L.paper.g / 255.0f, pb = L.paper.b / 255.0f;
        for (size_t i = 0; i < size_t(c.w) * c.h; i++) { float* d = &c.c[i * 4]; d[0] = pr; d[1] = pg; d[2] = pb; d[3] = 1.0f; }
    }
    const auto tc = std::chrono::steady_clock::now();
    for (const Cell& cell : page_cells()) {
        if (stop()) return done(true);
        Contour pts = cell.pts;
        for (Pt& p : pts) { p.x = ox + p.x * s; p.y = p.y * s; }
        if (o.w > 1920 * s + 1) {   // ultrawide: the outer panels reach the canvas sides
            for (Pt& p : pts) { if (p.x < ox + 1) p.x = std::min(p.x, -400.0f * s); if (p.x > ox + 1920 * s - 1) p.x = std::max(p.x, float(c.w) + 400 * s); }
        }
        const Contour inner = inset(pts, 6 * s), ink = inset(pts, 8 * s);
        fill(c, poly_mask(inner, cl), L.border);
        const Mask im = poly_mask(ink, cl);
        if (im.empty()) continue;
        const Image* a = art ? art->get(cell.tex) : nullptr;
        if (a) {
            const auto tt = std::chrono::steady_clock::now();
            const int sx = int(cell.box[0] * a->w), sy = int(cell.box[1] * a->h);
            const int sw = std::max(1, int((cell.box[2] - cell.box[0]) * a->w)), sh = std::max(1, int((cell.box[3] - cell.box[1]) * a->h));
            const float bx = float(im.x), by = float(im.y), bw = float(im.w), bh = float(im.h);
            if (o.tone == TONE_DIMMED) {   // the art's own colours over white paper, at 42 % brightness and a little less colour
                fill(c, im, { 107, 107, 107 });
                Tint tint; tint.r = tint.g = tint.b = 0.42f; tint.to = { 46, 40, 20 }; tint.mix = 0.2f;
                const float k = std::max(bw / float(sw), bh / float(sh)), vw = bw / k, vh = bh / k;
                image(c, *a, float(sx) + (float(sw) - vw) / 2, float(sy) + (float(sh) - vh) / 2, vw, vh, bx, by, bw, bh, 1.0f, tint, &im, cell.flip);
                S.ms_tone += ms_since(tt);
            } else {
                const Image toned = tone_image(*a, sx, sy, sw, sh, L.dark, L.mid, L.light, 0.01f, cell.flip);
                S.ms_tone += ms_since(tt);
                if (toned.ok()) {   // cover the panel's box (crop the toned picture to the box's aspect, centred), only inside the ink area
                    const float k = std::max(bw / float(toned.w), bh / float(toned.h)), vw = bw / k, vh = bh / k;
                    image(c, toned, (float(toned.w) - vw) / 2, (float(toned.h) - vh) / 2, vw, vh, bx, by, bw, bh, 1.0f, Tint(), &im);
                }
            }
            S.cells_art++;
        } else {
            const float y0 = float(im.y), y1 = float(im.y + im.h);
            fill_vgrad(c, im, Ramp{ { 0.0f, L.light }, { 1.0f, L.mid } }, y0, y1);
            S.cells_flat++;
        }
    }
    S.ms_cells = ms_since(tc);
    const Halftone dots(std::max(3, int(std::lround(6 * s))), std::max(0.6f, 1.0f * s));
    for (int y0 = 0; y0 < c.h; y0 += 64) {
        if (stop()) return done(true);
        dots.draw(c, 0, y0, c.w, std::min(64, c.h - y0), L.dots, L.dots_a);
    }
    if (o.tone != TONE_PAGE) {   // pull the eye to the centre: darken towards the corners (an analytic stand-in for round 2's blurred ellipse)
        for (int y = 0; y < c.h; y++) {
            if ((y & 63) == 0 && stop()) return done(true);
            for (int x = 0; x < c.w; x++) {
                const float u = (float(x) + 0.5f - c.w / 2.0f) / (c.w / 2.0f + 200 * s), v = (float(y) + 0.5f - c.h / 2.0f) / (c.h / 2.0f + 260 * s);
                const float k = 0.85f * std::clamp((std::sqrt(u * u + v * v) - 0.55f) / 0.6f, 0.0f, 1.0f);
                float* d = &c.c[(size_t(y) * c.w + x) * 4];
                d[0] *= 1 - k; d[1] *= 1 - k; d[2] *= 1 - k;
            }
        }
    }
    if (o.strips) {
        const auto ts = std::chrono::steady_clock::now();
        const float th = 96 * s, ty = -40 * s, bh = 95 * s, byy = float(c.h) - 56 * s;
        const Image* up = art ? art->get(COMIC_UP) : nullptr;
        const Image* dn = art ? art->get(COMIC_DN) : nullptr;
        if (stop()) return done(true);
        const Mask su = up ? alpha_mask(*up, 0, ty, float(c.w), th, cl) : rect_mask(0, ty, float(c.w), th, cl);
        shadow(c, blur(su, 8 * s), 0, 6 * s, { 0, 0, 0 }, 0.5f);
        draw_piece(c, art, COMIC_UP, 0, ty, float(c.w), th);
        if (stop()) return done(true);
        const Mask sd = dn ? alpha_mask(*dn, 0, byy, float(c.w), bh, cl) : rect_mask(0, byy, float(c.w), bh, cl);
        shadow(c, blur(sd, 8 * s), 0, -6 * s, { 0, 0, 0 }, 0.5f);
        draw_piece(c, art, COMIC_DN, 0, byy, float(c.w), bh);
        S.ms_strips = ms_since(ts);
    }
    return done(false);
}

// A composed page, immutable once published. Shared: a snapshot (BackdropCache::page()) stays valid after close() and on any thread.
struct BackdropPage {
    int w = 0, h = 0;
    std::vector<uint8_t> pic;   // straight RGBA, w x h: what the overlay blits
    Canvas canvas;              // premultiplied float; only with BackdropOpts::keep_canvas (else empty)
    BackdropStats st;
};

// The composed page of an open page.
//   Threads: ONE owner thread calls every member (the page's thread, never the render thread). The worker touches only its own job.
//   Art: shared and immutable once published: load it fully, then hand over the pointer. The worker holds a reference, so the art lives
//   until the worker is done even if the caller drops it. A different art pointer (art that finished loading after the page opened) is a
//   new key: start() composes again.
//   start(): composes on a worker thread (poll ready() or page() each frame; until then the page shows flat paper). close(): never waits:
//   the worker is cancelled and handed to a reaper; it is joined by a later start() / poll() once it has stopped, or by the destructor.
//   compose_now(): the same on the caller's thread.
//   Failures (out of memory, options out of range, no thread): ready() stays false, failed() and why() say so, and log_once() returns one
//   line for the caller's log the first time it is asked; start() with the same key tries again.
//   set_worker_setup(): run first on every worker thread (the port lowers the thread's priority there; this header has no Windows calls).
class BackdropCache {
public:
    using Spawn = std::function<std::thread(std::function<void()>)>;
    BackdropCache() = default;
    BackdropCache(const BackdropCache&) = delete;
    BackdropCache& operator=(const BackdropCache&) = delete;
    ~BackdropCache()
    {
        close();
        for (Dead& d : reap_) if (d.th.joinable()) d.th.join();   // each was cancelled: it stops within one step
    }
    void set_worker_setup(std::function<void()> f) { setup_ = std::move(f); }
    void set_spawn(Spawn s) { spawn_ = std::move(s); }   // tests: a spawn that throws stands for a thread the system refused
    void compose_now(std::shared_ptr<const OnlineArt> art, const BackdropOpts& o)
    {
        if (open_ && key_same(art, o) && ready()) return;
        close();
        composes_++;
        try {
            auto j = std::make_shared<Job>();
            run(*j, art.get(), o);   // run() catches everything the compose throws and records why
            j->done.store(true, std::memory_order_release);
            job_ = j; art_ = std::move(art); opts_ = o; open_ = !j->failed;
        } catch (...) {   // not even the job could be allocated: stay closed (ready() stays false)
            job_.reset(); open_ = false;
        }
    }
    void start(std::shared_ptr<const OnlineArt> art, const BackdropOpts& o)
    {
        poll();
        if (open_ && key_same(art, o) && !failed()) return;   // already composed or composing for this page
        close();
        auto j = std::make_shared<Job>();
        composes_++;
        try {
            std::function<void()> setup = setup_;
            th_ = spawn_([j, art, o, setup] {
                if (setup) { try { setup(); } catch (...) {} }
                run(*j, art.get(), o);
                j->done.store(true, std::memory_order_release);
            });
        } catch (const std::exception& e) {
            j->failed = true; j->why = std::string("no worker thread (") + e.what() + ")";
            j->done.store(true, std::memory_order_release);
            job_ = j; open_ = false;   // closed: the next start() tries again
            return;
        }
        job_ = j; art_ = std::move(art); opts_ = o; open_ = true;
    }
    bool ready() const { return job_ && job_->done.load(std::memory_order_acquire) && !job_->failed; }
    bool failed() const { return job_ && job_->done.load(std::memory_order_acquire) && job_->failed; }
    std::string why() const { return failed() ? job_->why : std::string(); }
    // one line for the log, once per failure ("" when there is nothing new)
    std::string log_once()
    {
        if (!failed() || job_->logged) return std::string();
        job_->logged = true;
        return "online page backdrop: " + job_->why + "; the page shows flat paper";
    }
    // the composed page (null until ready); keep the snapshot as long as needed
    std::shared_ptr<const BackdropPage> page() const { return ready() ? job_->page : nullptr; }
    const BackdropOpts& opts() const { return opts_; }
    bool open() const { return open_; }
    int composes() const { return composes_; }
    size_t reaping() const { return reap_.size(); }   // cancelled workers not yet joined
    void close()
    {
        if (job_) job_->cancel.store(true, std::memory_order_relaxed);
        if (th_.joinable()) reap_.push_back({ std::move(th_), job_ });
        job_.reset(); art_.reset(); open_ = false;
        poll();
    }
    // joins the cancelled workers that have stopped (never waits; start() and close() call it)
    void poll()
    {
        for (size_t i = 0; i < reap_.size();) {
            if (reap_[i].job->done.load(std::memory_order_acquire)) { reap_[i].th.join(); reap_.erase(reap_.begin() + long(i)); }
            else i++;
        }
    }
    // for tests: wait for a running compose (true when it is ready)
    bool wait(int ms) const
    {
        for (int i = 0; i < ms && job_ && !job_->done.load(std::memory_order_acquire); i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return ready();
    }
private:
    struct Job {
        std::shared_ptr<const BackdropPage> page;   // written by the worker before `done`
        std::string why;
        bool failed = false, logged = false;
        std::atomic<bool> done{ false }, cancel{ false };
    };
    struct Dead { std::thread th; std::shared_ptr<Job> job; };
    static void run(Job& j, const OnlineArt* art, const BackdropOpts& o)
    {
        try {
            auto pg = std::make_shared<BackdropPage>();
            Canvas c = compose_backdrop(art, o, &pg->st, &j.cancel);
            if (pg->st.cancelled || j.cancel.load()) { j.failed = true; j.why = "cancelled"; return; }
            if (!pg->st.why.empty()) { j.failed = true; j.why = pg->st.why; return; }
            if (!to_rgba(c, pg->pic, &j.cancel)) { j.failed = true; j.why = "cancelled"; return; }
            pg->w = c.w; pg->h = c.h;
            if (o.keep_canvas) pg->canvas = std::move(c);
            j.page = std::move(pg);
        } catch (const std::bad_alloc&) {
            j.failed = true; j.why = "out of memory while composing";
        } catch (const std::exception& e) {
            j.failed = true; j.why = std::string("compose failed (") + e.what() + ")";
        } catch (...) {
            j.failed = true; j.why = "compose failed (unknown error)";
        }
    }
    bool key_same(const std::shared_ptr<const OnlineArt>& art, const BackdropOpts& o) const { return art.get() == art_.get() && o == opts_; }
    std::shared_ptr<Job> job_;
    std::shared_ptr<const OnlineArt> art_;
    std::thread th_;
    std::vector<Dead> reap_;
    std::function<void()> setup_;
    Spawn spawn_ = [](std::function<void()> f) { return std::thread(std::move(f)); };
    BackdropOpts opts_;
    bool open_ = false;
    int composes_ = 0;
};

// ---- plate and sweep -------------------------------------------------------------------------------------------------------------------
struct PlateStyle {
    float alpha = 0.94f;          // the glass
    bool gold_edge = true, dots = true;
    Rgba rim{ 70, 70, 78 };
    float shadow_dx = 12, shadow_dy = 14, shadow_blur = 16, shadow_a = 0.6f;   // design px (scaled by s)
};
// A dark slanted plate in the box (x, y, w, h) leaning `lean` (frame.plate). s = layout scale (canvas height / 1080).
inline void plate(Canvas& c, ShadowCache& sc, float x, float y, float w, float h, float s = 1.0f, const PlateStyle& ps = PlateStyle(), float lean = kLean)
{
    const Clip cl = clip_of(c);
    const Contour pts = para(x, y, w, h, lean);
    if (ps.shadow_a > 0) shadow(c, sc.para(w, h, lean, ps.shadow_blur * s), x + ps.shadow_dx * s, y + ps.shadow_dy * s, { 0, 0, 0 }, ps.shadow_a);
    fill(c, poly_mask(inset(pts, -3 * s), cl), { 6, 6, 8 });
    const Mask m = poly_mask(pts, cl);
    fill_vgrad(c, m, Ramp{ { 0.0f, { 40, 40, 46, ps.alpha } }, { 0.18f, { 27, 27, 32, ps.alpha } }, { 1.0f, { 15, 15, 18, ps.alpha } } }, y, y + h - 1);
    if (ps.dots) {   // halftone in the top-left corner, fading out (a blurred ellipse, cached per plate size)
        char k[64];
        std::snprintf(k, sizeof k, "fade %.2f %.2f %.3f", w, h, s);
        const Mask& fade = sc.get(k, [&] {
            Mask e = blur(poly_mask(ellipse(0.05f * w, -0.175f * h, 0.4f * w, 0.725f * h)), 60 * s);
            for (float& v : e.a) v *= 26 / 255.0f;
            return e;
        });
        Halftone(std::max(3, int(std::lround(7 * s))), 1.3f * s).draw(c, int(x), int(y), int(w) + 1, int(h) + 1, { 255, 255, 255 }, 1.0f, &m, &fade,
                                                                       int(std::lround(x)), int(std::lround(y)));
    }
    rim(c, pts, std::max(1.0f, 1.0f * s), ps.rim);
    fill(c, poly_mask(Contour{ pts[0], pts[1], { pts[1].x - 1, pts[1].y + 3 * s }, { pts[0].x - 1, pts[0].y + 3 * s } }, cl), { 120, 120, 132 }, 0.7f);
    if (ps.gold_edge) {
        const Pt bl = pts[3], br = pts[2];
        fill_hgrad(c, poly_mask(Contour{ { bl.x + 1, bl.y - 5 * s }, { br.x - 1, br.y - 5 * s }, br, bl }, cl), gold_fade_ramp(), bl.x, br.x);
    }
}
// The focus sweep in the box (x, y, w, h) (frame.sweep): one per screen.
inline void sweep(Canvas& c, ShadowCache& sc, float x, float y, float w, float h, float s = 1.0f, float strength = 1.0f, float lean = kLean)
{
    const Clip cl = clip_of(c);
    shadow(c, sc.para(w, h, lean, 10 * s), x, y, { 255, 196, 40 }, 0.55f * strength);
    const Mask m = para_mask(x, y, w, h, lean, cl);
    fill_hgrad(c, m, Ramp{ { 0.0f, { 255, 248, 214 } }, { 0.22f, { 255, 226, 96 } }, { 0.62f, { 240, 182, 30, 0.96f } }, { 1.0f, { 214, 130, 16, 0.0f } } }, x, x + w - 1);
    fill_vgrad(c, m, Ramp{ { 0.0f, { 255, 255, 255, 120 / 255.0f } }, { 0.45f, { 255, 255, 255, 0.0f } }, { 1.0f, { 120, 60, 0, 60 / 255.0f } } }, y, y + h - 1);
    const Ramp hair{ { 0.0f, { kGold.r, kGold.g, kGold.b, 0.0f } }, { 0.08f, kGoldHi }, { 0.7f, { kGold.r, kGold.g, kGold.b, 200 / 255.0f } }, { 1.0f, { kGold.r, kGold.g, kGold.b, 0.0f } } };
    for (float yy : { y - 6 * s, y + h + 4 * s }) edge_line(c, { x - 10 * s, yy + 1 * s }, { x + w + 30 * s, yy + 1 * s }, 2 * s, hair);
}

}  // namespace jpui

#endif
