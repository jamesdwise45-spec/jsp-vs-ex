// jsp_online_menu_paint.h -- ENHANCEMENT (online menus, layout B; JSP_ONLINE_MENU_B=1, off by default): paints a jomb::PageView into a
// jpskin::Canvas with Lane F's primitives (jsp_ui_draw.h, jsp_ui_text.h, jsp_ui_backdrop.h) and the game's own art read from the player's disc
// at run time (jsp_online_art.h: tab plates, L1 / R1, title slab, hero pictures, host plate, person icons, value arrow, legend capsule, Square /
// Triangle; jsp_pick_art.h: the system font, Cross / Circle). Every piece may be missing: its flat shape is drawn instead (draw_piece).
// Geometry: jsp_online_menu_layout.h (r3.py's numbers). Header only and pure; host-tested (pixels, margins) and desk-rendered to PNG by
// installer/tools/online_menu_test.cpp with placeholder art only.
//
// Text: headings, tabs, tile names and values in the port's heavy italic (menu_font.jmf: heavy_text, its gold ramp, rim and shadow); body text
// in the game's system font when it was read, else the heavy font in one flat colour. Both print ASCII only (jpui::ascii: '?' for the rest).
// Sizes follow r3.py: a heavy size is the Arial Black size of the previews (cap = 0.72 x size), a body size is its cap height.
//
// Static: nothing here loops. The busy icon is painted apart (paint_busy) so the glue can step it without repainting the page.
#ifndef JSP_ONLINE_MENU_PAINT_H
#define JSP_ONLINE_MENU_PAINT_H

#include "jsp_online_menu_flow.h"
#include "jsp_ui_backdrop.h"

#include <cctype>
#include <cmath>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace jomb {

using jpui::Canvas;
using jpui::Rgba;
using jpui::Mask;
using jpui::Contour;
using jpui::Pt;

struct Res {
    const jponl::OnlineArt* online = nullptr;   // the game's online art (any piece may be missing)
    const jpart::Art* art = nullptr;            // the after-match art: the system font, Cross / Circle glyphs, the busy icon
    const jpui::Jmf* jmf = nullptr;             // the port's heavy italic (menu_font.jmf)
    const jpui::BackdropPage* page = nullptr;   // the composed manga page at the canvas size (null: flat paper)
};
// Per open page (cleared at close): blurred shadows, label ink boxes, the blurred base under a dialog.
struct PaintCache {
    jpui::ShadowCache sc;
    std::map<std::string, std::pair<float, float>> ink;   // "size|text" -> ink left offset and width (design px)
    std::string blur_key; Canvas blurred;
    float tab_size = 0;   // the tab label size for this font (tab_label_size), 0 = not measured yet
    jpart::Image pip_gold; const void* pip_src = nullptr;   // the person mark recoloured gold (r3 pips), built once per art
    jpart::Image rays; const void* rays_src = nullptr;      // the burst as pale light (r3 rooms_empty), built once per art
    int paints = 0, blurs = 0;
    void clear() { sc.clear(); ink.clear(); blur_key.clear(); blurred = Canvas(); tab_size = 0; pip_gold = jpart::Image(); pip_src = nullptr; rays = jpart::Image(); rays_src = nullptr; }
};

inline constexpr Rgba kOff{ 236, 236, 240 }, kInkC{ 16, 12, 6 }, kGoldTxt{ 255, 214, 72 }, kErrTxt{ 255, 150, 110 };

class Painter {
public:
    enum Align { LEFT_ = 0, RIGHT_ = 1, CENTER_ = 2 };
    Painter(Canvas& c, const Res& r, PaintCache& pc) : c_(c), r_(r), pc_(pc), f_(frame_for(c.w, c.h)) {}
    const Frame& frame() const { return f_; }

    // ---- text ------------------------------------------------------------------------------------------------------------------------
    enum Fill { F_GOLD, F_OFFWHITE, F_FLAT };
    bool heavy_ok() const { return r_.jmf && r_.jmf->ok(); }
    float hscale(float size) const { return heavy_ok() ? 0.72f * size * f_.s / float(r_.jmf->cap) : 0; }
    // advance width in design px
    float heavy_w(const std::string& t, float size) const
    {
        if (heavy_ok()) return r_.jmf->width(fold_latin(t), hscale(size)) / f_.s;
        if (body_font()) return body_w(t, 0.72f * size);
        return 0.6f * size * float(t.size());   // no font at all: an estimate (nothing is drawn)
    }
    // the label's ink: left offset from the pen and width (design px), measured on the font's body plane (cached)
    std::pair<float, float> ink(const std::string& t, float size)
    {
        const std::string k = std::to_string(int(size)) + "|" + t;
        auto it = pc_.ink.find(k);
        if (it != pc_.ink.end()) return it->second;
        std::pair<float, float> v{ 0, heavy_w(t, size) };
        if (heavy_ok()) {
            const float sc = 0.72f * size / float(r_.jmf->cap);   // at design scale (s = 1): the same ink for every output size
            const Mask m = jpui::jmf_mask(*r_.jmf, 0, 200, t, sc, r_.jmf->planes() ? 3 : 0);
            int lo = -1, hi = -1;
            for (int i = 0; i < m.w; i++) {
                bool any = false;
                for (int j = 0; j < m.h && !any; j++) any = m.a[size_t(j) * m.w + i] > 40 / 255.0f;
                if (any) { if (lo < 0) lo = i; hi = i; }
            }
            if (lo >= 0) v = { float(m.x + lo), float(hi - lo + 1) };
        }
        pc_.ink[k] = v;
        return v;
    }
    // ink top and bottom relative to the baseline (design px, negative = above): "Hgjy", r3.py _ref_ink
    std::pair<float, float> ink_rows(const std::string& t, float size)
    {
        if (!heavy_ok()) return { -0.72f * size, 0.2f * size };
        const float sc = 0.72f * size / float(r_.jmf->cap);
        const Mask m = jpui::jmf_mask(*r_.jmf, 0, 200, t, sc, r_.jmf->planes() ? 3 : 0);
        int lo = -1, hi = -1;
        for (int j = 0; j < m.h; j++) {
            bool any = false;
            for (int i = 0; i < m.w && !any; i++) any = m.a[size_t(j) * m.w + i] > 40 / 255.0f;
            if (any) { if (lo < 0) lo = j; hi = j; }
        }
        return lo < 0 ? std::pair<float, float>{ -0.72f * size, 0 } : std::pair<float, float>{ float(m.y + lo) - 200, float(m.y + hi + 1) - 200 };
    }
    // heavy italic, pen at x, baseline at base (design px); returns the advance (design px)
    float heavy(const std::string& t, float x, float base, float size, Fill fill, Rgba col = kOff, bool rim = false, float shade = 0, float alpha = 1, Align al = LEFT_)
    {
        const float w = heavy_w(t, size);
        if (al == CENTER_) x -= w / 2; else if (al == RIGHT_) x -= w;
        if (heavy_ok()) {
            jpui::HeavyStyle st;
            st.fill = fill == F_GOLD ? jpui::gold_ramp() : fill == F_OFFWHITE ? jpui::Ramp{ { 0.0f, { 255, 255, 255 } }, { 0.6f, { 236, 236, 240 } }, { 1.0f, { 196, 196, 204 } } }
                                     : jpui::Ramp::flat(col);
            st.rim = rim ? Rgba{ 10, 10, 12, 1.0f } : Rgba{ 0, 0, 0, 0.0f };
            if (shade > 0) { st.shadow = { 0, 0, 0, shade }; st.shadow_dx = 4 * f_.s; st.shadow_dy = 5 * f_.s; st.shadow_blur = 3 * f_.s; }
            jpui::heavy_text(c_, *r_.jmf, f_.X(x), f_.Y(base), fold_latin(t), hscale(size), st, alpha);
        } else if (body_font()) {
            body(t, x, base, 0.72f * size, fill == F_GOLD ? kGoldTxt : fill == F_OFFWHITE ? kOff : col, LEFT_, alpha);
        }
        return w;
    }
    const jpart::Font* body_font() const { return r_.art && r_.art->font.ok() && r_.art->font.cap > 0 ? &r_.art->font : nullptr; }
    float body_w(const std::string& t, float cap) const
    {
        if (const jpart::Font* fo = body_font()) return fo->width(fold_latin(t), cap * f_.s / float(fo->cap)) / f_.s;
        if (heavy_ok()) return r_.jmf->width(fold_latin(t), cap * f_.s / float(r_.jmf->cap)) / f_.s;
        return 0.55f * cap * float(t.size());
    }
    // body text, pen at x, baseline at base, cap height `cap` (design px); returns the width
    float body(const std::string& t, float x, float base, float cap, Rgba col, Align al = LEFT_, float alpha = 1)
    {
        const float w = body_w(t, cap);
        if (al == CENTER_) x -= w / 2; else if (al == RIGHT_) x -= w;
        if (const jpart::Font* fo = body_font()) c_.text(*fo, f_.X(x), f_.Y(base), fold_latin(t), cap * f_.s / float(fo->cap), col.r, col.g, col.b, alpha * col.a);
        else if (heavy_ok()) {
            jpui::HeavyStyle st; st.fill = jpui::Ramp::flat(col); st.rim = { 0, 0, 0, 0.0f };
            jpui::heavy_text(c_, *r_.jmf, f_.X(x), f_.Y(base), fold_latin(t), cap * f_.s / float(r_.jmf->cap), st, alpha);
        }
        return w;
    }
    std::vector<std::string> wrap(const std::string& t, float cap, float width) const
    {
        std::vector<std::string> out; std::string cur;
        size_t i = 0;
        while (i < t.size()) {
            while (i < t.size() && t[i] == ' ') i++;
            size_t j = i; while (j < t.size() && t[j] != ' ') j++;
            if (j == i) break;
            const std::string w = t.substr(i, j - i), nx = cur.empty() ? w : cur + " " + w;
            if (body_w(nx, cap) <= width || cur.empty()) cur = nx; else { out.push_back(cur); cur = w; }
            i = j;
        }
        if (!cur.empty()) out.push_back(cur);
        return out;
    }
    std::string fit(const std::string& t, float cap, float width) const
    {
        return jpui::ellipsize(fold_latin(t), width, [&](const std::string& q) { return body_w(q, cap); });
    }

    // ---- shapes (design px in, canvas px out) ------------------------------------------------------------------------------------------
    Contour para_c(const Para& p, float lean = kShear) const { return jpui::para(f_.X(p.x), f_.Y(p.y), f_.L(p.w), f_.L(p.h), lean); }
    Mask para_m(const Para& p, float lean = kShear) const { return jpui::poly_mask(para_c(p, lean), jpui::clip_of(c_)); }
    void fill(const Mask& m, Rgba col, float a = 1) { jpui::fill(c_, m, col, a); }
    void shadow_of(const Mask& m, float dx, float dy, float blur, float a, Rgba col = { 0, 0, 0 })
    {
        if (m.empty()) return;
        jpui::shadow(c_, jpui::blur(m, blur * f_.s), dx * f_.s, dy * f_.s, col, a);
    }
    void glow_of(const Mask& m, float blur, Rgba col, float a)
    {
        Mask g = jpui::blur(m, blur * f_.s);
        for (float& v : g.a) v = std::min(1.0f, v * a);
        jpui::fill(c_, g, col);
    }
    void plate(const Para& p, bool gold_foot = true)
    {
        jpui::PlateStyle ps; ps.alpha = 0.95f; ps.gold_edge = gold_foot; ps.shadow_dx = 12; ps.shadow_dy = 16; ps.shadow_blur = 18; ps.shadow_a = 0.45f;
        const Contour c = para_c(p);
        jpui::shadow(c_, pc_.sc.para(f_.L(p.w), f_.L(p.h), kShear, 2 * f_.s), f_.X(p.x) + 3 * f_.s, f_.Y(p.y) + 4 * f_.s, { 0, 0, 0 }, 0.55f);   // contact
        jpui::plate(c_, pc_.sc, f_.X(p.x), f_.Y(p.y), f_.L(p.w), f_.L(p.h), f_.s, ps);
        (void)c;
    }
    void sweep(const Para& p) { jpui::sweep(c_, pc_.sc, f_.X(p.x), f_.Y(p.y), f_.L(p.w), f_.L(p.h), f_.s); }
    void rule(float x, float y, float w, Rgba col = { 96, 96, 108 })
    {
        jpui::hgrad(c_, int(f_.X(x)), int(f_.Y(y)), int(f_.L(w)), std::max(1, int(std::lround(f_.s))), jpui::Ramp{ { 0.0f, col }, { 1.0f, { col.r, col.g, col.b, 0.0f } } });
    }
    bool piece(int p, float x, float y, float w, float h, float alpha = 1, const jpui::Tint& t = jpui::Tint())
    {
        return jpui::draw_piece(c_, r_.online, p, f_.X(x), f_.Y(y), f_.L(w), f_.L(h), alpha, t);
    }
    const jpart::Image* online(int p) const { return r_.online ? r_.online->get(p) : nullptr; }

    // a chip (frame.chip): kind 0 gold, 1 dark, 2 off; returns its width (design px)
    float chip(const std::string& t, float x, float base, int kind)
    {
        const float tw = heavy_w(t, 17) + 0.5f * float(t.size()), h = 28, w = tw + 30, y = base - 21;
        const Mask m = para_m(Para{ x, y, w, h });
        if (kind == 0) {
            jpui::fill_vgrad(c_, m, jpui::Ramp{ { 0.0f, { 255, 222, 90 } }, { 1.0f, { 222, 152, 22 } } }, f_.Y(y), f_.Y(y + h));
            heavy(t, x + w / 2, base, 17, F_FLAT, { 24, 16, 4 }, false, 0, 1, CENTER_);
        } else if (kind == 1) {
            fill(m, { 10, 10, 12 });
            jpui::rim(c_, para_c(Para{ x, y, w, h }), std::max(1.0f, f_.s), jpui::kGold);
            heavy(t, x + w / 2, base, 17, F_FLAT, jpui::kGold, false, 0, 1, CENTER_);
        } else {
            fill(m, { 70, 70, 76 });
            heavy(t, x + w / 2, base, 17, F_FLAT, { 170, 170, 176 }, false, 0, 1, CENTER_);
        }
        return w;
    }
    // the 5-step signal meter (frame.signal; port-drawn)
    void signal(float x, float y, int bars, float h = 26, bool ink_on = false)
    {
        for (int i = 0; i < 5; i++) {
            const float bh = std::floor(h * (0.36f + 0.16f * float(i))), bx = x + float(i) * 9, by = y + h - bh;
            Rgba col = i < bars ? Rgba{ 250, 206, 52 } : Rgba{ 70, 70, 76 };
            if (bars <= 1 && i < bars) col = { 232, 76, 52 };
            if (ink_on) col = i < bars ? kInkC : Rgba{ 120, 84, 20 };
            fill(jpui::rect_mask(f_.X(bx), f_.Y(by), f_.L(6), f_.L(bh), jpui::clip_of(c_)), col);
        }
    }
    static int bars_of(int ms) { return ms < 0 ? 0 : ms < 50 ? 5 : ms < 80 ? 4 : ms < 120 ? 3 : ms < 180 ? 2 : 1; }
    // signal bars + "~42" + "ms" (r3.py ping; the figure is this game's round trip to the server, so it is marked "~")
    void ping(float x, float base, int ms, bool big = false, bool on_sweep = false)
    {
        const float h = big ? 32 : 24;
        signal(x, base - h, bars_of(ms), h, on_sweep);
        const Rgba col = on_sweep ? kInkC : ms < 0 ? Rgba{ 170, 170, 180 } : ms < 80 ? kGoldTxt : ms < 150 ? Rgba{ 240, 150, 40 } : Rgba{ 236, 84, 60 };
        const std::string n = ms < 0 ? std::string("--") : "~" + std::to_string(ms);
        const float nx = x + 56 + (big ? 8 : 0);
        const float w = big ? heavy(n, nx, base, 34, F_OFFWHITE) : heavy(n, nx, base, 24, F_FLAT, col);
        body("ms", nx + w + 4 + 0.25f * (big ? 34 : 24), base, big ? 16 : 14, on_sweep ? Rgba{ 84, 56, 8 } : Rgba{ 170, 170, 180 });   // r3 measures the slanted ink
    }
    void pips(float x, float base, int filled, int total, float size = 24)
    {
        if (total > 4) size = 22;
        const jpart::Image* on = online(jponl::PERSON_ON);
        if (on && pc_.pip_src != on) {   // r3 pips: the filled mark's grey levels mapped from deep amber to pale gold, its alpha kept
            pc_.pip_gold = *on; pc_.pip_src = on;
            for (size_t i = 0; i + 3 < pc_.pip_gold.px.size(); i += 4) {
                uint8_t* q = &pc_.pip_gold.px[i];
                const float l = (0.299f * q[0] + 0.587f * q[1] + 0.114f * q[2]) / 255.0f;
                q[0] = uint8_t(106 + (255 - 106) * l + 0.5f); q[1] = uint8_t(67 + (226 - 67) * l + 0.5f); q[2] = uint8_t(122 * l + 0.5f);
            }
        }
        jpui::Tint gold; gold.r = 1.0f; gold.g = 0.86f; gold.b = 0.45f;
        for (int i = 0; i < total; i++) {
            const float px = x + float(i) * (size - 2), py = base - size + 2;
            if (i < filled && on) jpui::image(c_, pc_.pip_gold, f_.X(px), f_.Y(py), f_.L(size), f_.L(size), 1);
            else piece(i < filled ? jponl::PERSON_ON : jponl::PERSON_OFF, px, py, size, size, 1, i < filled ? gold : jpui::Tint());
        }
    }
    void caps(const std::string& t, float x, float base, Rgba col = { 156, 156, 168 }, float cap = 15) { body(t, x, base, cap, col); }
    // a button glyph 40 x 40, all four from the game's pad_texture (as round 3 draws them; Cross / Circle fall back to the after-match
    // art's), else its flat shape
    void glyph(int g, float x, float y, float sz = 40)
    {
        const jpart::Image* im = nullptr;
        if (g == G_CROSS) im = online(jponl::PAD_CROSS);
        if (g == G_CIRCLE) im = online(jponl::PAD_CIRCLE);
        if (!im && r_.art && g == G_CROSS && r_.art->pad[jpart::PG_CROSS].ok()) im = &r_.art->pad[jpart::PG_CROSS];
        if (!im && r_.art && g == G_CIRCLE && r_.art->pad[jpart::PG_CIRCLE].ok()) im = &r_.art->pad[jpart::PG_CIRCLE];
        if (g == G_SQUARE) im = online(jponl::PAD_SQUARE);
        if (g == G_TRIANGLE) im = online(jponl::PAD_TRIANGLE);
        if (im) { jpui::image(c_, *im, f_.X(x), f_.Y(y), f_.L(sz), f_.L(sz), 1); return; }
        const float cx = f_.X(x + sz / 2), cy = f_.Y(y + sz / 2), r = f_.L(sz / 2 - 1);
        const jpui::Clip cl = jpui::clip_of(c_);
        fill(jpui::poly_mask(jpui::ellipse(cx, cy, r, r), cl), { 34, 34, 40 });
        jpui::rim(c_, jpui::ellipse(cx, cy, r, r), std::max(1.5f, 2 * f_.s), { 200, 200, 206 });
        const float k = r * 0.45f, t = std::max(1.5f, 3 * f_.s);
        if (g == G_CROSS) {
            jpui::edge_line(c_, { cx - k, cy - k }, { cx + k, cy + k }, t, jpui::Ramp::flat({ 120, 170, 240 }));
            jpui::edge_line(c_, { cx - k, cy + k }, { cx + k, cy - k }, t, jpui::Ramp::flat({ 120, 170, 240 }));
        } else if (g == G_CIRCLE) jpui::rim(c_, jpui::ellipse(cx, cy, k, k), t, { 240, 110, 110 });
        else if (g == G_SQUARE) jpui::rim(c_, Contour{ { cx - k, cy - k }, { cx + k, cy - k }, { cx + k, cy + k }, { cx - k, cy + k } }, t, { 230, 140, 210 });
        else jpui::rim(c_, Contour{ { cx, cy - k }, { cx + k, cy + k * 0.8f }, { cx - k, cy + k * 0.8f } }, t, { 110, 220, 190 });
    }

    // ---- the frame ----------------------------------------------------------------------------------------------------------------------
    void world()
    {
        if (r_.page && r_.page->w == c_.w && r_.page->h == c_.h && !r_.page->pic.empty()) {
            const std::vector<uint8_t>& p = r_.page->pic;
            for (size_t i = 0; i < size_t(c_.w) * c_.h; i++) {
                const float a = p[i * 4 + 3] / 255.0f;
                float* d = &c_.c[i * 4];
                d[0] = p[i * 4] / 255.0f * a; d[1] = p[i * 4 + 1] / 255.0f * a; d[2] = p[i * 4 + 2] / 255.0f * a; d[3] = a;
            }
        } else {
            for (size_t i = 0; i < size_t(c_.w) * c_.h; i++) { float* d = &c_.c[i * 4]; d[0] = 233 / 255.0f; d[1] = 233 / 255.0f; d[2] = 235 / 255.0f; d[3] = 1; }
        }
        // the title slab, from the left edge of the canvas to the 16:9 box's 1056 (r3.py world)
        const float sx = -32 * f_.s, sw = 1056 * f_.s + f_.ox + 32 * f_.s, sy = f_.Y(kTitleY), sh = f_.L(kTitleH);
        if (const jpart::Image* im = online(jponl::TITLE_BAR)) {
            const Mask a = jpui::alpha_mask(*im, sx, sy, sw, sh, jpui::clip_of(c_));
            shadow_of(a, 8, 10, 12, 0.6f);
            jpui::image(c_, *im, sx, sy, sw, sh, 1);
        } else {
            jpui::draw_piece(c_, nullptr, jponl::TITLE_BAR, sx, sy, sw, sh);
        }
        // the help band, full width
        const float by = f_.Y(kBandY), bh = f_.L(kBandH);
        fill(jpui::rect_mask(0, by, float(c_.w), bh, jpui::clip_of(c_)), { 22, 22, 26, 238 / 255.0f });
        jpui::Halftone(std::max(3, int(std::lround(6 * f_.s))), 1.0f * f_.s).draw(c_, 0, int(by), c_.w, int(bh), { 255, 255, 255 }, 12 / 255.0f);
        jpui::hgrad(c_, 0, int(by), c_.w, std::max(2, int(std::lround(3 * f_.s))),
                    jpui::Ramp{ { 0.0f, { 245, 190, 40, 0.0f } }, { 0.12f, jpui::kGold }, { 0.88f, jpui::kGold }, { 1.0f, { 245, 190, 40, 0.0f } } });
        fill(jpui::rect_mask(0, by + bh, float(c_.w), std::max(1.0f, 2 * f_.s), jpui::clip_of(c_)), { 0, 0, 0, 200 / 255.0f });
    }
    void title(const std::string& t) { heavy(t, 112, kTitleY + 88, 64, F_GOLD, kOff, true, 0.7f); }
    void badge(const std::string& t)
    {
        const float tw = heavy_w(t, 30), w = tw + 70, h = 56, y = 104, x = kW - kM - 24 - w;
        const Para p{ x, y, w, h };
        const Mask m = para_m(p);
        shadow_of(m, 6, 7, 7, 0.6f);
        fill(jpui::poly_mask(jpui::inset(para_c(p), -3 * f_.s), jpui::clip_of(c_)), { 12, 12, 14 });
        jpui::fill_vgrad(c_, m, jpui::Ramp{ { 0.0f, { 255, 232, 120 } }, { 0.5f, { 246, 194, 44 } }, { 1.0f, { 206, 132, 20 } } }, f_.Y(y), f_.Y(y + h));
        fill(para_m(Para{ x + 6, y + 3, w - 12, 3 }, 1.0f / 3.0f), { 255, 250, 214 }, 0.8f);
        heavy(t, x + w / 2 + 2, y + 38, 30, F_FLAT, { 28, 20, 6 }, false, 0, 1, CENTER_);
    }
    void help(const std::string& t, bool err)
    {
        if (const jpart::Image* g = online(jponl::GHOST)) {   // the ghost "Online Battle" word at 28 %, cropped to its ink (r3 help_text)
            int x0 = g->w, y0 = g->h, x1 = -1, y1 = -1;
            for (int y = 0; y < g->h; y++)
                for (int x = 0; x < g->w; x++)
                    if (g->px[(size_t(y) * g->w + x) * 4 + 3]) { x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y); }
            if (x1 >= x0 && y1 >= y0) {
                const float sw = float(x1 - x0 + 1), sh = float(y1 - y0 + 1);
                const float gh = std::min(sh * 1.1f, kBandH - 8), gw = sw * gh / sh;
                jpui::image(c_, *g, float(x0), float(y0), sw, sh, f_.X(kW - gw - 56), f_.Y(kBandY + (kBandH - gh) / 2 + 4), f_.L(gw), f_.L(gh), 0.28f);
            }
        }
        body(fit(t, 24, kW - 216 - 120), 216, kBandY + kBandH / 2 + 11, 24, err ? kErrTxt : Rgba{ 244, 244, 246 });
    }
    void legend(const std::vector<LegendV>& items, const std::string& right)
    {
        const float x0 = kLegX0, x1 = kLegX1, y = kLegY, h = kLegH;
        const jpart::Image* l = online(jponl::LEGEND_L); const jpart::Image* mid = online(jponl::LEGEND_M); const jpart::Image* r = online(jponl::LEGEND_R);
        float lw = 28, rw = 28;
        if (l && mid && r) {
            lw = float(l->w) * h / float(l->h); rw = float(r->w) * h / float(r->h);
            const Mask sh = jpui::rect_mask(f_.X(x0), f_.Y(y), f_.L(x1 - x0), f_.L(h), jpui::clip_of(c_));
            shadow_of(sh, 5, 6, 6, 0.6f);
            piece(jponl::LEGEND_L, x0, y, lw, h); piece(jponl::LEGEND_M, x0 + lw, y, x1 - x0 - lw - rw, h); piece(jponl::LEGEND_R, x1 - rw, y, rw, h);
        } else {   // flat: a dark capsule with gold rims
            const Contour cap{ { f_.X(x0 + 20), f_.Y(y) }, { f_.X(x1 - 20), f_.Y(y) }, { f_.X(x1), f_.Y(y + h / 2) }, { f_.X(x1 - 20), f_.Y(y + h) }, { f_.X(x0 + 20), f_.Y(y + h) }, { f_.X(x0), f_.Y(y + h / 2) } };
            const Mask m = jpui::poly_mask(cap, jpui::clip_of(c_));
            shadow_of(m, 5, 6, 6, 0.6f);
            fill(m, { 20, 20, 24, 0.96f });
            jpui::rim(c_, cap, std::max(1.0f, 2 * f_.s), { 180, 150, 60 });
        }
        float x = x0 + lw + 22;
        for (const LegendV& it : items) {
            glyph(it.glyph, x, y + (h - 40) / 2);
            x += 50;
            x += body(it.word, x, y + h / 2 + 10, 21, kOff) + 36;
        }
        if (!right.empty()) heavy(right, x1 - rw - 14, y + h / 2 + 11, 24, F_OFFWHITE, kOff, false, 0, 1, RIGHT_);
    }

    // ---- the tab component ------------------------------------------------------------------------------------------------------------
    // The tab label's size: kTabLabel (34, cap 25), made smaller only when this font's ink from its tallest ascender to its deepest descender
    // (kTabRef) would leave less than 14 px of solid core above or below (the spec's minimum; the core is 64 px tall). Arial Black, the previews'
    // stand-in, fits at 34; Fira Sans Heavy Italic (menu_font.jmf) reaches further both ways and is set a little smaller.
    static constexpr const char* kTabRef = "HSbdfghjklpqy";
    float tab_label_size()
    {
        if (pc_.tab_size > 0) return pc_.tab_size;
        const std::pair<float, float> rr = ink_rows(kTabRef, kTabLabel);
        const float ext = rr.second - rr.first, room = (kTabH - kFT - kFB) - 2 * 14 - 1;
        pc_.tab_size = ext > room && ext > 0 ? kTabLabel * room / ext : kTabLabel;
        return pc_.tab_size;
    }
    float tab_base()
    {
        const std::pair<float, float> rr = ink_rows(kTabRef, tab_label_size());
        return std::round(core_cy() - (rr.first + rr.second) / 2);
    }
    // One plate of the row, 9-sliced from the game's brush texture (or its flat core). Returns the plate's alpha mask (canvas px).
    Mask tab_plate(float x, float w, int state)
    {
        const float y = kTabY, h = kTabH;
        const jpart::Image* tex = online(state == TAB_ACTIVE ? jponl::TAB_2 : jponl::TAB_0);
        Canvas pl; pl.make(std::max(1, int(std::ceil(f_.L(w))) + 2), std::max(1, int(std::ceil(f_.L(h))) + 2));
        const float px = f_.X(x), py = f_.Y(y);
        const float ofx = std::floor(px), ofy = std::floor(py);
        if (tex) {
            const Slice9 s9 = slice9(px - ofx, py - ofy, f_.L(w), f_.L(h), tex->w, tex->h);
            // the fringe at its fixed scale, the core stretched (r3.py slice9)
            Slice9 d = s9;
            d.dx[1] = d.dx[0] + kFL * f_.s; d.dx[2] = d.dx[3] - kFR * f_.s; d.dy[1] = d.dy[0] + kFT * f_.s; d.dy[2] = d.dy[3] - kFB * f_.s;
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++) {
                    const float dw = d.dx[i + 1] - d.dx[i], dh = d.dy[j + 1] - d.dy[j];
                    if (dw > 0 && dh > 0) jpui::image(pl, *tex, s9.sx[i], s9.sy[j], s9.sx[i + 1] - s9.sx[i], s9.sy[j + 1] - s9.sy[j], d.dx[i], d.dy[j], dw, dh, 1);
                }
        } else {   // flat: the solid core with short brush ends
            const float cx0 = px - ofx + kFL * f_.s * 0.6f, cx1 = px - ofx + f_.L(w) - kFR * f_.s * 0.6f, cy0 = py - ofy + kFT * f_.s, cy1 = py - ofy + f_.L(h) - kFB * f_.s;
            const Rgba col = state == TAB_ACTIVE ? Rgba{ 246, 200, 40 } : Rgba{ 14, 14, 16 };
            jpui::fill(pl, jpui::poly_mask(Contour{ { cx0 + 8 * f_.s, cy0 }, { cx1 + 6 * f_.s, cy0 + 4 * f_.s }, { cx1, cy1 }, { cx0 - 6 * f_.s, cy1 - 3 * f_.s } }), col);
        }
        Mask a; a.make(int(ofx), int(ofy), pl.w, pl.h);
        for (size_t i = 0; i < a.a.size(); i++) a.a[i] = std::clamp(pl.c[i * 4 + 3], 0.0f, 1.0f);
        shadow_of(a, 5, 7, 6, 0.6f);
        if (state == TAB_ACTIVE) glow_of(a, 12, { 255, 196, 40 }, 0.9f);
        if (state == TAB_FOCUSED) { fill(jpui::dilate(a, std::max(1, int(std::lround(3 * f_.s)))), { 255, 255, 255 }); glow_of(a, 10, { 255, 255, 255 }, 0.8f); }
        jpui::blit(c_, pl, int(ofx), int(ofy), state == TAB_DISABLED ? 0.6f : 1.0f);
        return a;
    }
    struct RowOut { TabRow g; float base = 0; };
    RowOut tab_row(const std::vector<TabV>& tabs, const std::string& status)
    {
        const float ts = tab_label_size();
        std::vector<float> iw;
        for (const TabV& t : tabs) iw.push_back(ink(t.label, ts).second);
        RowOut o;
        const std::string st = fit(status, kStatusCap, kStatusTextMax);   // FIX (text review): never into R1
        o.g = jomb::tab_row(iw, st.empty() ? -1.0f : body_w(st, kStatusCap));
        const TabRow& g = o.g;
        piece(jponl::PAD_L1, g.glyph_l_x, g.glyph_y, kGlyph, kGlyph);
        o.base = tab_base();
        int active = -1;
        for (size_t i = 0; i < tabs.size(); i++) if (tabs[i].state == TAB_ACTIVE) active = int(i);
        for (int pass = 0; pass < 2; pass++)
            for (size_t i = 0; i < tabs.size(); i++) {
                if ((int(i) == active) != (pass == 1)) continue;   // the active plate last, so its fringe sits on top
                const TabV& t = tabs[i];
                tab_plate(g.x[i], g.w[i], t.state);
                const std::pair<float, float> in = ink(t.label, ts);
                const float lx = ink_left(g.x[i]) - in.first;
                if (t.state == TAB_ACTIVE) {
                    heavy(t.label, lx, o.base, ts, F_FLAT, { 20, 14, 4 });
                    const float cx = g.notch_cx(int(i));
                    fill(jpui::poly_mask(Contour{ { f_.X(cx - kNotchW / 2), f_.Y(kRuleY - 1) }, { f_.X(cx + kNotchW / 2), f_.Y(kRuleY - 1) }, { f_.X(cx), f_.Y(kRuleY + kNotchH) } },
                                         jpui::clip_of(c_)), jpui::kGold);
                } else if (t.state == TAB_FOCUSED) {   // r3: white with its rim and a warm glow round the rim
                    if (heavy_ok())
                        glow_of(jpui::jmf_mask(*r_.jmf, f_.X(lx), f_.Y(o.base), t.label, hscale(ts), r_.jmf->planes() ? 2 : 0, jpui::clip_of(c_)), 6, { 255, 230, 140 }, 0.9f);
                    heavy(t.label, lx, o.base, ts, F_FLAT, { 255, 255, 255 }, true);
                }
                else if (t.state == TAB_DISABLED) heavy(t.label, lx, o.base, ts, F_FLAT, { 122, 122, 130 });
                else heavy(t.label, lx, o.base, ts, F_FLAT, { 232, 232, 236 }, true);
            }
        piece(jponl::PAD_R1, g.glyph_r_x, g.glyph_y, kGlyph, kGlyph);
        jpui::hgrad(c_, int(f_.X(g.rule_x)), int(f_.Y(g.rule_y)), int(f_.L(g.rule_w)), std::max(2, int(std::lround(3 * f_.s))),
                    jpui::Ramp{ { 0.0f, jpui::kGold }, { 0.75f, { 245, 190, 40, 190 / 255.0f } }, { 1.0f, { 245, 190, 40, 0.0f } } });
        if (g.status_x >= 0) {
            const Para p{ g.status_x, g.status_y, g.status_w, kStatusH };
            const Mask m = para_m(p);
            shadow_of(m, 4, 5, 5, 0.5f);
            fill(m, { 16, 16, 19 }, 0.9f);
            body(st, kW - kM - 28, g.status_y + 33, kStatusCap, { 224, 224, 232 }, RIGHT_);
        }
        return o;
    }

    // ---- tiles ----------------------------------------------------------------------------------------------------------------------
    static int hero_piece(int h)
    {
        switch (h) { case 1: return jponl::HERO_1; case 2: return jponl::HERO_2; case 3: return jponl::HERO_ONLINE; case 5: return jponl::HERO_5;
                     case 6: return jponl::HERO_6; case 7: return jponl::HERO_7; case 8: return jponl::HERO_8; default: return jponl::HERO_2; }
    }
    // a slanted window of hero art (screens.art_window): cover-cropped to the window, fading in from the left over `fade` of its width
    void art_window(int piece_id, const float box[4], const Para& win, float fade, float dim, bool bottom_fade = false)
    {
        const jpart::Image* im = online(piece_id);
        if (!im) return;
        Mask m = para_m(win);
        if (m.empty()) return;
        const float x0 = f_.X(win.x), x1 = f_.X(win.x + win.w), y0 = f_.Y(win.y), y1 = f_.Y(win.y + win.h);
        for (int j = 0; j < m.h; j++)
            for (int i = 0; i < m.w; i++) {
                const float u = (float(m.x + i) + 0.5f - x0) / std::max(1.0f, x1 - x0), v = (float(m.y + j) + 0.5f - y0) / std::max(1.0f, y1 - y0);
                float k = std::clamp(u / std::max(fade, 0.01f), 0.0f, 1.0f);
                if (bottom_fade) k *= std::clamp((1.0f - v) / 0.28f, 0.0f, 1.0f);
                m.a[size_t(j) * m.w + i] *= k;
            }
        const float sx = box[0] * im->w, sy = box[1] * im->h, sw = (box[2] - box[0]) * im->w, sh = (box[3] - box[1]) * im->h;
        const float dw = x1 - x0, dh = y1 - y0, k = std::max(dw / sw, dh / sh), vw = dw / k, vh = dh / k;
        jpui::Tint t; t.r = t.g = t.b = dim;
        jpui::image(c_, *im, sx + (sw - vw) / 2, sy + (sh - vh) / 2, vw, vh, x0, y0, dw, dh, 1, t, &m);
    }
    // the jagged burst just outside a focused tile (r3.py burst_edge): spikes on the left and right ends
    Contour burst(const Para& p) const
    {
        const Contour q = para_c(p);
        const float d = 14 * f_.s;
        static const float rnd[14] = { 0.95f, 1.21f, 0.7f, 1.12f, 0.83f, 1.27f, 0.66f, 1.05f, 0.9f, 1.18f, 0.74f, 1.3f, 0.86f, 1.0f };
        Contour out;
        out.push_back({ q[0].x, q[0].y - 4 * f_.s });
        out.push_back({ q[1].x + 4 * f_.s, q[1].y - 4 * f_.s });
        for (int i = 1; i < 14; i++) { const float t = float(i) / 14; out.push_back({ q[1].x + (q[2].x - q[1].x) * t + ((i % 2) ? d * rnd[i] : 2 * f_.s), q[1].y + (q[2].y - q[1].y) * t }); }
        out.push_back({ q[2].x + 4 * f_.s, q[2].y + 4 * f_.s });
        out.push_back({ q[3].x, q[3].y + 4 * f_.s });
        for (int i = 1; i < 14; i++) { const float t = float(i) / 14; out.push_back({ q[3].x + (q[0].x - q[3].x) * t - ((i % 2) ? d * rnd[13 - i] : 2 * f_.s), q[3].y + (q[0].y - q[3].y) * t }); }
        return out;
    }
    void tile(const Para& t, const TileV& v, bool focused)
    {
        const Para aw = tile_art(t);
        if (focused) {
            const Contour b = burst(t);
            const Mask bm = jpui::poly_mask(b, jpui::clip_of(c_));
            shadow_of(bm, 12, 16, 18, 0.5f); glow_of(bm, 18, { 255, 196, 40 }, 1.1f);
            fill(jpui::dilate(bm, std::max(1, int(std::lround(3 * f_.s)))), { 8, 8, 8 }); fill(bm, { 255, 214, 60 });
            const Mask m = para_m(t);
            fill(jpui::poly_mask(jpui::inset(para_c(t), -2 * f_.s), jpui::clip_of(c_)), { 8, 8, 8 });
            jpui::fill_hgrad(c_, m, jpui::Ramp{ { 0.0f, { 255, 242, 176 } }, { 0.35f, { 252, 208, 64 } }, { 1.0f, { 220, 146, 22 } } }, f_.X(t.x), f_.X(t.x + t.w));
            // 28 speed rays from the label (alpha 80 / 255), with a soft hole round it
            const float cx = f_.X(t.x + 150), cy = f_.Y(t.y + 70), R = f_.L(t.w + t.h) * 2;
            for (int i = 0; i < 28; i++) {
                const float a = float(i) / 28 * 6.2831853f + 0.03f * float((i * 7) % 5 - 2), wd = 0.012f + 0.018f * float((i * 11) % 7) / 6;
                const float r0x = 120 * f_.s, r0y = 60 * f_.s;
                const Contour ray{ { cx + r0x * std::cos(a - wd), cy + r0y * std::sin(a - wd) }, { cx + R * std::cos(a - wd), cy + R * std::sin(a - wd) },
                                   { cx + R * std::cos(a + wd), cy + R * std::sin(a + wd) }, { cx + r0x * std::cos(a + wd), cy + r0y * std::sin(a + wd) } };
                Mask rm = jpui::poly_mask(ray, jpui::Clip{ m.x, m.y, m.w, m.h });
                for (float& q : rm.a) q *= 80 / 255.0f;
                for (int j = 0; j < rm.h; j++) for (int i2 = 0; i2 < rm.w; i2++) rm.a[size_t(j) * rm.w + i2] *= m.at(rm.x + i2, rm.y + j);
                fill(rm, { 196, 112, 8 });
            }
            art_window(hero_piece(v.hero), v.box, aw, 0.4f, 1.0f);
            jpui::fill_vgrad(c_, m, jpui::Ramp{ { 0.0f, { 255, 255, 255, 110 / 255.0f } }, { 0.35f, { 255, 255, 255, 0.0f } }, { 1.0f, { 0, 0, 0, 0.0f } } }, f_.Y(t.y), f_.Y(t.y + t.h));
            const float tw = heavy_w(v.name, kTileName);
            const Para lp{ t.x + 32, t.y + 24, tw + 48, 64 };
            const Mask lm = para_m(lp);
            shadow_of(lm, 5, 6, 4, 0.55f);
            fill(jpui::poly_mask(jpui::inset(para_c(lp), -2 * f_.s), jpui::clip_of(c_)), { 8, 8, 8 }); fill(lm, { 252, 252, 250 });
            heavy(v.name, t.x + kTileNameX, t.y + kTileNameBase, kTileName, F_FLAT, { 10, 10, 12 });
            body(fit(v.sub, kTileSubCap, kTileSubW), t.x + kTileSubX, t.y + kTileSubBase, kTileSubCap, { 34, 20, 2 });
            float cx2 = t.x + 32;
            for (const ChipV& ch : v.chips) cx2 += chip(ch.text, cx2, t.y + t.h - 28, ch.kind == 0 ? 1 : ch.kind) + 8;
        } else {
            plate(t, false);
            art_window(hero_piece(v.hero), v.box, aw, 0.4f, 0.55f);
            if (v.off) heavy(v.name, t.x + kTileNameX, t.y + kTileNameBase, kTileName, F_FLAT, { 122, 122, 130 });   // FIX (text review): "Coming later", greyed
            else heavy(v.name, t.x + kTileNameX, t.y + kTileNameBase, kTileName, F_OFFWHITE, kOff, true);
            body(fit(v.sub, kTileSubCap, kTileSubW), t.x + kTileSubX, t.y + kTileSubBase, kTileSubCap, v.off ? Rgba{ 150, 150, 158 } : Rgba{ 214, 214, 222 });
            float cx2 = t.x + 32;
            for (const ChipV& ch : v.chips) cx2 += chip(ch.text, cx2, t.y + t.h - 28, ch.kind) + 8;
        }
    }

    // ---- lists ----------------------------------------------------------------------------------------------------------------------
    void room_rows(const Para& L, const std::vector<RoomV>& rows, int sel, float y0, float pitch, const RoomCols& cols, float sweep_w)
    {
        for (size_t k = 0; k < rows.size(); k++) {
            const RoomV& r = rows[k];
            const float b = y0 + float(k) * pitch;
            const bool on = int(k) == sel;
            if (on) sweep(Para{ edge_x(L, b + 16) + 12, b - 42, sweep_w > 0 ? sweep_w : L.w - kShear * L.h - 40, 56 });   // r3: top width - 40
            const Rgba col = on ? kInkC : Rgba{ 242, 242, 246 }, sub = on ? Rgba{ 84, 56, 8 } : Rgba{ 164, 164, 174 };
            const float x = text_x(L, b);
            const std::string nm = jpui::ellipsize(fold_latin(r.name), cols.host - 24, [&](const std::string& q) { return heavy_w(q, 28); });
            if (on) heavy(nm, x, b, 28, F_FLAT, col); else heavy(nm, x, b, 28, F_OFFWHITE, kOff, true);
            body(fit(r.host, 19, cols.mode - cols.host - 16), x + cols.host, b - 1, 19, sub);
            body(r.mode, x + cols.mode, b - 1, 20, col);
            pips(x + cols.players, b + 2, r.n, r.max);
            ping(x + cols.ping, b, r.ms, false, on);
        }
    }
    void list_head(const Para& L, float hy, const RoomCols& cols, float rule_w)
    {
        const float x = text_x(L, hy);
        caps("ROOM", x, hy); caps("HOST", x + cols.host, hy); caps("MODE", x + cols.mode, hy); caps("PLAYERS", x + cols.players, hy); caps("SERVER", x + cols.ping, hy);
        rule(text_x(L, hy + 16) - 8, hy + 16, rule_w);
    }
    // a player icon (the game's online_room player_icon_000..003) in a slanted black frame with a thin gold rim; no icon art: the person mark
    void icon_frame(float x, float y, int icon, float s = 56)
    {
        const Para p{ x, y, s + 8, s };
        const Mask m = para_m(p, 6 / s);
        shadow_of(m, 3, 4, 3, 0.6f);
        fill(jpui::poly_mask(jpui::inset(para_c(p, 6 / s), -2 * f_.s), jpui::clip_of(c_)), { 8, 8, 10 });
        fill(m, { 34, 34, 40 });
        if (const jpart::Image* im = online(jponl::PLAYER_ICON_0 + (icon & 3)))
            jpui::image(c_, *im, 0, 0, float(im->w), float(im->h), f_.X(x + 4), f_.Y(y), f_.L(s), f_.L(s), 1, jpui::Tint(), &m);
        else piece(jponl::PERSON_L_ON, x + 4 + s * 0.15f, y + s * 0.08f, s * 0.75f, s * 0.9f);
        jpui::rim(c_, para_c(p, 6 / s), std::max(1.0f, f_.s), { 200, 160, 50 });
    }

    // ---- screens --------------------------------------------------------------------------------------------------------------------
    void hub(const PageView& v)
    {
        if (!v.tiles.empty() && v.tiles.size() == 4) {   // Play
            for (int pass = 0; pass < 2; pass++)
                for (int k = 0; k < 4; k++) if ((k == v.tile_focus) == (pass == 1)) tile(jomb::tile(k), v.tiles[size_t(k)], k == v.tile_focus);
            recent(v);
        } else if (v.tiles.size() == 2) {   // Rooms
            const Para t0 = jomb::tile(0), t2 = jomb::tile(2);
            for (int pass = 0; pass < 2; pass++) {
                if ((v.side_focus == 0) == (pass == 1)) tile(t0, v.tiles[0], v.side_focus == 0);
                if ((v.side_focus == 1) == (pass == 1)) tile(t2, v.tiles[1], v.side_focus == 1);
            }
            const Para L = hub_rooms_plate();
            plate(L);
            heavy("Open rooms", text_x(L, kTop + 56), kTop + 56, 36, F_GOLD, kOff, true);
            body(v.rooms_note, text_x(L, kTop + 56) + 280, kTop + 54, 18, { 168, 168, 178 });
            if (!v.state_title.empty()) {
                heavy(v.state_title, text_x(L, kTop + 200), kTop + 200, 40, F_GOLD, kOff, true, 0.8f);
                body(v.state_line1, text_x(L, kTop + 248), kTop + 248, 22, { 236, 236, 240 });
            } else {
                list_head(L, kHubRoomsHead, kHubCols, 1120);
                room_rows(L, v.rooms, v.room_sel, kHubRoomsY0, kRoomPitch, kHubCols, kHubSweepW);
            }
            if (!v.rooms_foot.empty()) body(v.rooms_foot, text_x(L, kBot - 32), kBot - 32, 18, { 160, 160, 170 });
        }
    }
    void recent(const PageView& v)
    {
        const Para R = recent_plate();
        plate(R);
        heavy("Recent opponents", text_x(R, kTop + 56), kTop + 56, 36, F_GOLD, kOff, true);
        if (!v.recent_on || v.recent.empty()) {   // the calm empty state
            body(v.recent_on ? "Players you met online." : "Off on this PC.", text_x(R, kTop + 92), kTop + 92, 19, { 188, 188, 198 });
            const std::string t = v.recent_on ? "No one yet. After an online fight, your opponent shows here."
                                              : "Turn it on in Online Settings > Discord. The names stay on this PC only.";
            float yy = kTop + 168;
            for (const std::string& ln : wrap(t, 20, R.w - 120)) { body(ln, text_x(R, yy), yy, 20, { 214, 214, 222 }); yy += 32; }
            return;
        }
        body("Cross: make a room to play again.", text_x(R, kTop + 92), kTop + 92, 19, { 188, 188, 198 });
        for (size_t k = 0; k < v.recent.size(); k++) {
            const float y = kRecentY0 + float(k) * kRecentPitch, b = y + 34;
            const bool on = int(k) == v.recent_focus;
            if (k) rule(text_x(R, y) - 8, y - 4, 560);
            if (on) sweep(Para{ text_x(R, y + 40) - 16, y + 4, 600, 64 });
            icon_frame(text_x(R, y + 40), y + 8, v.recent[k].icon);
            if (on) heavy(v.recent[k].name, text_x(R, b) + 80, b, 28, F_FLAT, { 14, 12, 10 }); else heavy(v.recent[k].name, text_x(R, b) + 80, b, 28, F_OFFWHITE, kOff, true);
            body(v.recent[k].line, text_x(R, b + 28) + 80, b + 28, 17, on ? Rgba{ 80, 50, 6 } : Rgba{ 168, 168, 178 });
        }
    }
    void rooms(const PageView& v)
    {
        const Para L = rooms_list_plate(), R = rooms_detail_plate();
        plate(L);
        if (v.rooms.empty()) {   // empty / loading / error (r3.py rooms_empty)
            if (const jpart::Image* bu = online(jponl::BURST)) {   // the game's burst behind the message: its grey levels x 0.30 as pale light
                if (pc_.rays_src != bu) {
                    pc_.rays = *bu; pc_.rays_src = bu;
                    for (size_t i = 0; i + 3 < pc_.rays.px.size(); i += 4) {
                        uint8_t* q = &pc_.rays.px[i];
                        const float l = (0.299f * q[0] + 0.587f * q[1] + 0.114f * q[2]) * 0.30f * (q[3] / 255.0f);
                        q[0] = 255; q[1] = 236; q[2] = 180; q[3] = uint8_t(std::min(255.0f, l + 0.5f));
                    }
                }
                const Para win{ kM + 6, kTop + 4, 1148, kBot - kTop - 8 };
                const Mask m = para_m(win);
                const float bx[4] = { 0.08f, 0.0f, 0.92f, 1.0f };
                const float sx = bx[0] * bu->w, sw = (bx[2] - bx[0]) * bu->w, sh = float(bu->h);
                const float dw = f_.L(win.w), dh = f_.L(win.h), k = std::max(dw / sw, dh / sh), vw = dw / k, vh = dh / k;
                jpui::image(c_, pc_.rays, sx + (sw - vw) / 2, (sh - vh) / 2, vw, vh, f_.X(win.x), f_.Y(win.y), dw, dh, 1, jpui::Tint(), &m);
            }
            const float cx = 640;
            heavy(v.state_title, cx, kTop + 120, 52, F_GOLD, kOff, true, 0.8f, 1, CENTER_);
            body(v.state_line1, cx, kTop + 176, 22, { 240, 240, 244 }, CENTER_);
            body(v.state_line2, cx, kTop + 212, 22, { 240, 240, 244 }, CENTER_);
            const float b1 = kTop + 296;
            if (v.empty_focus == 0) sweep(Para{ 336, b1 - 42, 656, 56 }); else sweep(Para{ 352, b1 + 72 - 42, 560, 56 });
            if (v.empty_focus == 0) heavy("Create a Room", 392, b1, 40, F_FLAT, { 14, 12, 10 }); else heavy("Create a Room", 392, b1, 40, F_OFFWHITE, kOff, true);
            heavy(v.create_sub, 392 + heavy_w("Create a Room", 40) + 16, b1 - 2, 20, F_FLAT, v.empty_focus == 0 ? Rgba{ 70, 44, 6 } : Rgba{ 190, 190, 198 });
            if (v.empty_focus == 1) heavy("Search Again", 408, b1 + 72, 38, F_FLAT, { 14, 12, 10 }); else heavy("Search Again", 408, b1 + 72, 38, F_OFFWHITE, kOff, true);
            body("Checks again every 5 s while this page is open.", cx, kBot - 32, 17, { 160, 160, 170 }, CENTER_);
            plate(R);
            heavy("Play with friends", text_x(R, kTop + 56), kTop + 56, 36, F_GOLD, kOff, true);
            float yy = kTop + 104;
            for (const std::string& ln : wrap("Create a Room, then tell your friends your online name. They pick your room from this list. Everyone needs the same version.", 20, 540)) {
                body(ln, text_x(R, yy), yy, 20, { 226, 226, 232 }); yy += 32;
            }
            if (const jpart::Image* ch = online(jponl::CHARA)) {
                const float cw = float(ch->w) * 0.72f, chh = float(ch->h) * 0.72f, px = kW - kM - cw + 24, py = kBot - chh + 2;
                shadow_of(jpui::alpha_mask(*ch, f_.X(px), f_.Y(py), f_.L(cw), f_.L(chh), jpui::clip_of(c_)), 10, 8, 10, 0.6f);
                piece(jponl::CHARA, px, py, cw, chh);
            }
            return;
        }
        list_head(L, kPageHead, kPageCols, 1080);
        room_rows(L, v.rooms, v.room_sel, kPageY0, kRoomPitch, kPageCols, 0);
        if (!v.rooms_foot.empty()) body(v.rooms_foot, text_x(L, kBot - 24), kBot - 24, 17, { 160, 160, 170 });
        plate(R);
        if (!v.has_detail) return;
        const RoomV& d = v.detail;
        const float box[4] = { 0.50f, 0.05f, 0.95f, 0.75f };
        art_window(jponl::HERO_2, box, Para{ R.x + 296, kTop + 3, R.w - kShear * R.h - 300, 152 }, 0.65f, 0.6f, true);   // r3: top width - 300
        const auto ex = [&](float y) { return text_x(R, y); };
        heavy(jpui::ellipsize(fold_latin(d.name), R.w - 120, [&](const std::string& q) { return heavy_w(q, 40); }), ex(kTop + 64), kTop + 64, 40, F_GOLD, kOff, true, 0.8f);
        piece(jponl::HOST, ex(kTop + 112), kTop + 82, 112, 38);
        heavy(d.host, ex(kTop + 112) + 128, kTop + 112, 26, F_OFFWHITE, kOff, true);
        const float cy = kTop + 168;
        float x = ex(cy);
        if (d.rb == int(jor::Rb::Yes)) x += chip("ROLLBACK", x, cy, 0) + 8;
        else if (d.rb == int(jor::Rb::Maybe)) x += chip("ROLLBACK IF SAME VERSION", x, cy, 2) + 8;
        else x += chip("GAME NETCODE", x, cy, 2) + 8;
        std::string mk = d.mode; for (char& ch : mk) ch = char(std::toupper((unsigned char)ch));
        chip(mk, x, cy, 1);
        float yy = kTop + 232;
        caps("PLAYERS", ex(yy), yy - 2);
        pips(ex(yy) + 160, yy + 4, d.n, d.max, 28);
        body(std::to_string(d.n) + " of " + std::to_string(d.max), ex(yy) + 160 + float(d.max) * 26 + 16, yy, 20, { 236, 236, 240 });
        yy += 40;
        caps("VERSION", ex(yy), yy - 2); body(d.version, ex(yy) + 160, yy, 20, { 236, 236, 240 }); yy += 40;
        caps("NETCODE", ex(yy), yy - 2);
        for (const std::string& ln : wrap(d.netcode, 17, R.w - 240)) { body(ln, ex(yy) + 160, yy, 17, { 204, 204, 212 }); yy += 26; }
        const float py = kBot - 40;
        ping(ex(py), py, d.ms, true);
        body(fit(d.ms < 0 ? std::string("Not measured yet") : std::string(jor::ping_verdict(d.ms)) + ": your ping to the server", 19, right_x(R, py) - ex(py) - 240), ex(py) + 200, py - 2, 19, { 204, 204, 212 });
    }
    void settings(const PageView& v)
    {
        const Para L = settings_plate(), R = settings_detail();
        plate(L);
        for (size_t k = 0; k < v.rows.size(); k++) {
            const RowV& r = v.rows[k];
            const float b = kSetY0 + float(k) * kSetPitch;
            const bool on = int(k) == v.row_sel;
            if (r.sep) rule(text_x(L, b - 48) - 8, b - 48, 960, { 100, 100, 112 });
            if (on) sweep(sweep_box(L, b, kSetSweepW));
            if (on) heavy(r.label, text_x(L, b), b, kSetLabel, F_FLAT, { 14, 12, 10 }); else heavy(r.label, text_x(L, b), b, kSetLabel, F_OFFWHITE, kOff, true);
            if (r.value.empty() && !(on && v.picking)) continue;
            const float vx = set_value_right(b);
            const Rgba col = r.off ? Rgba{ 122, 122, 130 } : on ? kInkC : Rgba{ 236, 236, 240 };   // FIX (test15 review 6): a greyed row
            const float lw = heavy_w(r.label, kSetLabel);
            const float maxw = vx - (text_x(L, b) + lw + 48) - (r.cycles ? 40 : 0);
            const std::string val = on && v.picking ? r.value : fit(r.value, kSetValueCap, maxw);
            const float w = body(val, vx, b - 1, kSetValueCap, col, RIGHT_);
            if (on && v.picking) {   // the picker's place: a gold bar under the letter (or the empty slot after the last one)
                const std::string pre = val.substr(0, std::min(size_t(v.pick_pos), val.size()));
                const float x0 = vx - w + body_w(pre, kSetValueCap);
                const float cw = size_t(v.pick_pos) < val.size() ? body_w(val.substr(size_t(v.pick_pos), 1), kSetValueCap) : 16;
                fill(jpui::rect_mask(f_.X(x0), f_.Y(b + 6), f_.L(std::max(cw, 8.0f)), f_.L(4), jpui::clip_of(c_)), { 20, 14, 4 });
            }
            if (r.cycles) {
                jpui::Tint ink_t; if (on) { ink_t.mix = 1; ink_t.to = { 42, 26, 0 }; }
                if (const jpart::Image* a = online(jponl::ARROW)) {
                    jpui::image(c_, *a, f_.X(vx - w - 40), f_.Y(b - 22), f_.L(24), f_.L(24), 1, ink_t);
                    jpui::image(c_, *a, f_.X(vx + 16), f_.Y(b - 22), f_.L(24), f_.L(24), 1, ink_t, nullptr, true);
                } else {
                    const Rgba ac = on ? Rgba{ 42, 26, 0 } : jpui::kGold;
                    fill(jpui::poly_mask(Contour{ { f_.X(vx - w - 22), f_.Y(b - 22) }, { f_.X(vx - w - 22), f_.Y(b - 2) }, { f_.X(vx - w - 36), f_.Y(b - 12) } }, jpui::clip_of(c_)), ac);
                    fill(jpui::poly_mask(Contour{ { f_.X(vx + 18), f_.Y(b - 22) }, { f_.X(vx + 18), f_.Y(b - 2) }, { f_.X(vx + 32), f_.Y(b - 12) } }, jpui::clip_of(c_)), ac);
                }
            }
        }
        if (v.rows.empty()) {
            const float b = kSetY0;
            body("Version and online status.", text_x(L, b), b, 22, { 214, 214, 222 });
        }
        plate(R);
        const auto ex = [&](float y) { return text_x(R, y); };
        heavy(v.det_head, ex(kTop + 64), kTop + 64, 40, F_GOLD, kOff, true);
        rule(ex(kTop + 80), kTop + 80, 256, jpui::kGold);
        float yy = kTop + 128;
        if (!v.det_opts.empty()) {   // the netcode options, the working choice marked (r3.py settings_netcode)
            yy = kTop + 92;
            const float top_w = R.w - kShear * R.h;   // r3: the plate's top width - 88 (the box sits inside the slanted edge)
            std::vector<std::vector<std::string>> all;
            float total = 0;
            for (const OptV& o : v.det_opts) {
                all.push_back(wrap(o.text, 18, top_w - 136));
                if (all.back().size() > 2) { all.back().resize(2); all.back()[1] = fit(all.back()[1] + " ...", 18, top_w - 136); }
                total += 46 + 24 * float(all.back().size()) + 6;
            }
            if (yy + total > kBot - 8)   // another font wraps more: one line each, so every option stays on the plate
                for (size_t i = 0; i < all.size(); i++) if (all[i].size() > 1) all[i] = { fit(v.det_opts[i].text, 18, top_w - 136) };
            for (size_t oi = 0; oi < v.det_opts.size(); oi++) {
                const OptV& o = v.det_opts[oi];
                const std::vector<std::string>& lines = all[oi];
                const float hgt = 46 + 24 * float(lines.size());
                const Para box{ ex(yy + hgt) - 8, yy, top_w - 88, hgt };
                const Contour bc = jpui::para(f_.X(box.x), f_.Y(box.y), f_.L(box.w), f_.L(box.h), kShear);
                if (o.on) { fill(jpui::poly_mask(bc, jpui::clip_of(c_)), { 255, 214, 60 }, 0.12f); jpui::rim(c_, bc, std::max(1.0f, f_.s), jpui::kGold); }
                else jpui::rim(c_, bc, std::max(1.0f, f_.s), { 70, 70, 80 });
                if (o.on) heavy(o.name, ex(yy + 32) + 20, yy + 32, 24, F_GOLD); else heavy(o.name, ex(yy + 32) + 20, yy + 32, 24, F_OFFWHITE, kOff, true);
                if (o.on) chip("SELECTED", ex(yy + 32) + 20 + heavy_w(o.name, 24) + 16, yy + 30, 0);
                float ty = yy + 60;
                for (const std::string& ln : lines) { body(ln, ex(ty) + 20, ty, 18, o.on ? Rgba{ 220, 220, 228 } : Rgba{ 170, 170, 180 }); ty += 24; }
                yy += hgt + 6;
            }
            return;
        }
        for (const std::string& para_t : v.det_text) {
            for (const std::string& ln : wrap(para_t, 21, R.w - 128)) { body(ln, ex(yy), yy, 21, { 228, 228, 234 }); yy += 32; }
            yy += 12;
        }
        yy += 12;
        for (const auto& fct : v.det_facts) {
            if (fct.first == "STATUS" && v.det_ms > -2) {   // r3: the meter, "Connected", the figure in gold, the rest
                caps(fct.first, ex(yy), yy, jpui::kGold); yy += 48;
                signal(ex(yy), yy - 32, bars_of(v.det_ms), 32);
                heavy("Connected", ex(yy) + 64, yy, 30, F_OFFWHITE);
                const std::string n = v.det_ms < 0 ? std::string("--") : "~" + std::to_string(v.det_ms);
                const float w = heavy(n, ex(yy) + 272, yy, 30, F_FLAT, kGoldTxt);
                body("ms  " + v.det_rest, ex(yy) + 272 + w + 4 + 0.25f * 30, yy - 1, 18, { 194, 194, 204 });
                yy += 64;
                continue;
            }
            caps(fct.first, ex(yy), yy, jpui::kGold); yy += 40;
            for (const std::string& ln : wrap(fct.second, 21, R.w - 128)) { body(ln, ex(yy), yy, 21, { 236, 236, 240 }); yy += 32; }
            yy += 16;
        }
    }
    void code_page(const PageView& v)
    {
        const Para p{ 380, kTop + 40, 1160, 360 };
        plate(p);
        heavy("Type your friend's room code", text_x(p, kTop + 112), kTop + 112, 40, F_GOLD, kOff, true);
        // 9 slots as ABC-DEF-GHJ
        float x = 560;
        const float base = kTop + 248;
        for (int i = 0; i < jocode::kSymbols; i++) {
            if (i == 3 || i == 6) { heavy("-", x + 6, base, 64, F_OFFWHITE, kOff, true); x += 44; }
            const bool on = i == v.code_pos;
            const std::string ch = i < int(v.code.size()) ? v.code.substr(size_t(i), 1) : std::string("_");
            if (on) sweep(Para{ x - 12, base - 66, 72, 84 });
            if (on) heavy(ch, x + 28, base, 64, F_FLAT, { 14, 12, 10 }, false, 0, 1, CENTER_);
            else heavy(ch, x + 28, base, 64, i < int(v.code.size()) ? F_OFFWHITE : F_FLAT, { 120, 120, 128 }, i < int(v.code.size()), 0, 1, CENTER_);
            x += 86;
        }
        body("A room code is 9 characters: letters and digits, no I, L, O or U.", text_x(p, kTop + 336), kTop + 336, 20, { 200, 200, 208 });
    }
    // a dialog over the (already blurred) page (r3.py hub_loading / hub_error)
    void dialog(const DialogV& d)
    {
        const bool loading = d.kind == D_LOADING;
        const Para b = dialog_box(loading ? kLoadW : kErrW, loading ? kLoadH : kErrH);
        plate(b);
        const float x = b.x, y = b.y;
        if (loading) {
            heavy(d.title, x + 216, y + 96, 40, F_GOLD, kOff, true);
            body(d.line1, x + 216, y + 144, 21, { 232, 232, 238 });
            body(d.line2, x + 216, y + 180, 19, { 170, 170, 180 });
            heavy(d.timer, x + b.w - 160, y + 96, 30, F_OFFWHITE);
            rule(x + 64, y + 228, 720);
            glyph(G_CIRCLE, x + 200, y + 248);
            body(d.buttons.empty() ? std::string("Cancel") : d.buttons[0], x + 252, y + 278, 21, { 236, 236, 240 });
            body(d.small, x + 384, y + 278, 17, { 150, 150, 160 });
            return;
        }
        const bool err = d.kind == D_ERROR || d.kind == D_UNSAVED;
        Contour st;
        for (int i = 0; i < 16; i++) {
            const float a = float(i) * 3.14159265f / 8, k = (i % 2) ? 1.0f : 0.72f;
            st.push_back({ f_.X(x + 96 + 44 * std::cos(a) * k), f_.Y(y + 104 + 44 * std::sin(a) * k) });
        }
        const Mask sm = jpui::poly_mask(st, jpui::clip_of(c_));
        fill(jpui::dilate(sm, std::max(1, int(std::lround(3 * f_.s)))), { 8, 8, 8 });
        fill(sm, err ? Rgba{ 232, 76, 52 } : Rgba{ 246, 196, 44 });
        heavy(err ? "!" : "?", x + 96, y + 124, 52, F_FLAT, err ? Rgba{ 255, 255, 255 } : Rgba{ 30, 20, 4 }, false, 0, 1, CENTER_);
        heavy(d.title, x + 176, y + 88, 40, F_GOLD, kOff, true);
        float yy = y + 132;
        for (const std::string& line : { d.line1, d.line2 }) {   // one line each: a long one is set smaller (down to cap 16), then cut
            const float room = b.w - 176 - 56, w21 = body_w(line, 21), cap = w21 > room ? std::max(16.0f, 21 * room / w21) : 21.0f;
            body(fit(line, cap, room), x + 176, yy, cap, { 232, 232, 238 }); yy += 34;
        }
        if (!d.small.empty()) body(d.small, x + 176, y + 212, 16, { 140, 140, 150 });
        const float bb = y + 280;
        for (size_t i = 0; i < d.buttons.size() && i < 2; i++) {
            const float bx = i == 0 ? x + 160 : x + 480;
            const bool on = int(i) == d.focus;
            if (on) sweep(Para{ bx - 40, bb - 40, std::max(300.0f, heavy_w(d.buttons[i], 32) + 80), 54 });
            if (on) heavy(d.buttons[i], bx, bb, 32, F_FLAT, { 14, 12, 10 }); else heavy(d.buttons[i], bx, bb, 32, F_OFFWHITE, kOff, true);
        }
    }

    // The whole page. The dialog's base (the page under it) is blurred once and kept while the dialog stays up (PaintCache::blurred).
    void paint(const PageView& v)
    {
        pc_.paints++;
        if (v.dlg.kind != D_NONE) {
            PageView base = v; base.dlg = DialogV();
            const std::string k = base.key();
            if (pc_.blur_key != k || pc_.blurred.w != c_.w || pc_.blurred.h != c_.h) {
                paint_page(base);
                pc_.blurred = jpui::blur_canvas(c_, 5 * f_.s);
                for (size_t i = 0; i < pc_.blurred.c.size(); i += 4) { const float kk = 1 - 120 / 255.0f; pc_.blurred.c[i] *= kk; pc_.blurred.c[i + 1] *= kk; pc_.blurred.c[i + 2] *= kk; }
                pc_.blur_key = k; pc_.blurs++;
            }
            c_.c = pc_.blurred.c;
            dialog(v.dlg);
            return;
        }
        paint_page(v);
    }
    void paint_page(const PageView& v)
    {
        world();
        title(v.title);
        badge(v.badge);
        if (!v.tabs.empty()) tab_row(v.tabs, v.status);
        if (v.screen == S_HUB) hub(v);
        else if (v.screen == S_ROOMS) rooms(v);
        else if (v.screen == S_SETTINGS) settings(v);
        else code_page(v);
        help(v.help, v.help_err);
        legend(v.legend, v.version);
    }

private:
    Canvas& c_;
    const Res& r_;
    PaintCache& pc_;
    Frame f_;
};

// ---- the busy icon (the only motion): a ring of 8 dots, the lit one steps round; `phase` 0..7 ------------------------------------------
// Where it goes on the canvas (canvas px; w = 0: no busy icon on this view).
struct Rect { int x = 0, y = 0, w = 0, h = 0; };
inline Rect busy_rect(const PageView& v, int cw, int ch)
{
    if (v.dlg.kind != D_LOADING) return Rect();
    const Frame f = frame_for(cw, ch);
    const Para b = dialog_box(kLoadW, kLoadH);
    const int x = int(std::floor(f.X(b.x + 72))), y = int(std::floor(f.Y(b.y + 72))), s = int(std::ceil(f.L(112)));
    return Rect{ x, y, s, s };
}
// paints the icon into a canvas of the rect's size (transparent outside the dots); art: the game's busy icon when it was read
inline void paint_busy(Canvas& c, int phase, const jpart::Art* art)
{
    const float s = float(c.w) / 112.0f;
    if (art && art->busy.ok()) {   // the game's own icon, the dots ring lit round it
        jpui::image(c, art->busy, 0, 0, float(c.w), float(c.w) * float(art->busy.h) / float(art->busy.w), 0.85f);
    }
    for (int i = 0; i < 8; i++) {
        const float a = float(i) * 6.2831853f / 8 - 1.5707963f, cx = 56 * s + 40 * s * std::cos(a), cy = 56 * s + 40 * s * std::sin(a);
        const int age = ((phase - i) % 8 + 8) % 8;
        const float al = age == 0 ? 1.0f : age == 1 ? 0.6f : age == 2 ? 0.35f : 0.18f;
        jpui::fill(c, jpui::poly_mask(jpui::ellipse(cx, cy, 9 * s, 9 * s), jpui::clip_of(c)), jpui::kGold, al);
    }
}

}  // namespace jomb

#endif
