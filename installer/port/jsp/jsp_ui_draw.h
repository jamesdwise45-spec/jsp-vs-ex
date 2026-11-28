// ENHANCEMENT (online menu drawing groundwork; nothing calls it yet): the drawing primitives the online pages of the round-2 design need,
// on top of the after-match menu's CPU compositor (jpskin::Canvas, premultiplied float RGBA, jsp_pick_skin.h). Header only and pure (no
// Windows, toolkit or game calls); host-tested by installer/tools/ui_skin_test.cpp. The reference for every effect is the round-2 preview
// renderer (D:\jsp-audit\ui\round2\tools\ui.py and frame.py, Pillow); names and defaults follow it.
//
//   Mask        a coverage buffer (0..1) over a rectangle of the canvas; shapes are rasterized into masks, paints are drawn through them
//   poly_mask   any polygon (several contours, non-zero winding; a reversed inner contour cuts a hole), anti-aliased: 16 sub-rows per pixel
//               row, exact horizontal coverage on every sub-row (so a slanted edge is a true area average; a horizontal edge at a
//               fractional y is within 1/32 of its area)
//   para_mask   the design's slanted plate: a parallelogram whose top edge is shifted right by lean * h (lean 0.12, about 7 degrees)
//   inset       a convex polygon moved in (or out, d < 0) by d px along every edge's normal (rims, gutters, borders without erosion)
//   fill*       solid, vertical / horizontal multi-stop gradients (Ramp), a ramp along a line (edge_line), an image (bilinear, tint, flip)
//   blur        a Gaussian-like blur of a mask (3 box passes, sigma px; the result grows by about 3 sigma on each side); ShadowCache keeps
//               one blurred mask per shape size, so a page's plate shadows are blurred once per page open
//   dilate      a mask grown by r px (round 3's focused-tab rim); blur_rgba / blur_canvas: a whole canvas blurred at reduced size and
//               scaled back (round 3's dimmed dialog backdrop, once when the dialog opens, off the render thread)
// Bad input never crashes, hangs or allocates without bound: NaN / inf / far-away points give empty shapes, every mask is capped at
// kMaxMaskPx, float-to-int conversions are clamped, and nothing forms a pointer outside a buffer (see "Limits" below).
//   halftone    staggered screentone dots (anti-aliased discs) at low alpha, anchored to the canvas so tones line up across panels
//   duotone     a region's luminance mapped onto a dark / mid / light ramp; darken; tone_image does the same for an art picture
// Colours are 0..255 sRGB bytes with a 0..1 alpha (straight), as the rest of jpskin; the canvas stays premultiplied. No gamma handling.
#ifndef JSP_UI_DRAW_H
#define JSP_UI_DRAW_H

#include "jsp_pick_skin.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <initializer_list>
#include <map>
#include <string>
#include <vector>

namespace jpui {

using jpart::Image;
using jpskin::Canvas;

inline constexpr float kLean = 0.12f;   // the design's one lean: 0.12 px right per px up (6.8 degrees; lean_deg(7) = 0.1228)
inline float lean_deg(float deg) { return std::tan(deg * 3.14159265358979f / 180.0f); }

struct Pt { float x = 0, y = 0; };
struct Rgba { uint8_t r = 0, g = 0, b = 0; float a = 1.0f; };

// The design's palette (round 2, section 2).
inline constexpr Rgba kGoldHi{ 255, 226, 92, 1.0f }, kGold{ 245, 190, 40, 1.0f }, kGoldLo{ 214, 124, 18, 1.0f }, kInk{ 16, 16, 19, 1.0f };

// ---- gradients -------------------------------------------------------------------------------------------------------------------------
// Stops at t 0..1 (sorted); straight colours are interpolated, then premultiplied (as Pillow's vgrad + alpha_composite). Outside the first
// and last stop the end colours hold.
struct Stop { float t; Rgba c; };
struct Ramp {
    std::vector<Stop> s;
    Ramp() = default;
    Ramp(std::initializer_list<Stop> l) : s(l) {}
    static Ramp flat(Rgba c) { return Ramp{ { 0.0f, c } }; }
    void at(float t, float o[4]) const   // premultiplied
    {
        if (s.empty()) { o[0] = o[1] = o[2] = o[3] = 0; return; }
        const Stop* a = &s.front();
        const Stop* b = a;
        if (t <= s.front().t) b = a;
        else if (t >= s.back().t) a = b = &s.back();
        else for (size_t i = 0; i + 1 < s.size(); i++) if (t >= s[i].t && t <= s[i + 1].t) { a = &s[i]; b = &s[i + 1]; break; }
        const float u = b->t > a->t ? (t - a->t) / (b->t - a->t) : 0.0f;
        const float al = a->c.a + (b->c.a - a->c.a) * u;
        o[0] = (a->c.r + (b->c.r - a->c.r) * u) / 255.0f * al;
        o[1] = (a->c.g + (b->c.g - a->c.g) * u) / 255.0f * al;
        o[2] = (a->c.b + (b->c.b - a->c.b) * u) / 255.0f * al;
        o[3] = al;
    }
};
inline Ramp gold_ramp() { return Ramp{ { 0.0f, kGoldHi }, { 0.45f, kGold }, { 1.0f, kGoldLo } }; }   // the title / label gold (top to bottom)
// The gold foot line and hairline: full gold at the start, fading out towards the end.
inline Ramp gold_fade_ramp() { return Ramp{ { 0.0f, kGold }, { 0.55f, { kGoldLo.r, kGoldLo.g, kGoldLo.b, 220 / 255.0f } }, { 1.0f, { kGoldLo.r, kGoldLo.g, kGoldLo.b, 0.0f } } }; }

// ---- masks -----------------------------------------------------------------------------------------------------------------------------
struct Mask {
    int x = 0, y = 0, w = 0, h = 0;   // canvas pixel (x + i, y + j) is a[j * w + i]
    std::vector<float> a;
    void make(int X, int Y, int W, int H) { x = X; y = Y; w = std::max(W, 0); h = std::max(H, 0); a.assign(size_t(w) * size_t(h), 0.0f); }
    bool empty() const { return w <= 0 || h <= 0; }
    float at(int X, int Y) const { X -= x; Y -= y; return unsigned(X) < unsigned(w) && unsigned(Y) < unsigned(h) ? a[size_t(Y) * w + X] : 0.0f; }
    float sum() const { double s = 0; for (float v : a) s += v; return float(s); }
};
using Contour = std::vector<Pt>;
struct Clip { int x = INT_MIN / 4, y = INT_MIN / 4, w = INT_MAX / 2, h = INT_MAX / 2; };
inline Clip clip_of(const Canvas& c) { return Clip{ 0, 0, c.w, c.h }; }

// Limits. Bad numbers (NaN, inf, a division by zero in a layout) and runaway sizes give an empty shape, never a crash or a huge buffer:
// a point is usable when it is finite and within kMaxCoord of the origin; a mask (any buffer the shapes allocate) holds at most kMaxMaskPx
// pixels (a 4096 x 4096 area); a blur's sigma is cut to kMaxSigma. Float-to-int conversions go through ifloor / iceil (clamped, NaN = lo).
inline constexpr float kMaxCoord = 1e7f;
inline constexpr int64_t kMaxMaskPx = int64_t(16) << 20;
inline constexpr float kMaxSigma = 256.0f;
inline bool finite_pt(const Pt& p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::fabs(p.x) <= kMaxCoord && std::fabs(p.y) <= kMaxCoord; }
inline bool finite_all(std::initializer_list<float> v) { for (float f : v) if (!std::isfinite(f) || std::fabs(f) > kMaxCoord) return false; return true; }
inline int ifloor(double v, int lo, int hi) { if (!(v == v)) return lo; v = std::floor(v); return v <= double(lo) ? lo : v >= double(hi) ? hi : int(v); }
inline int iceil(double v, int lo, int hi) { if (!(v == v)) return lo; v = std::ceil(v); return v <= double(lo) ? lo : v >= double(hi) ? hi : int(v); }
inline bool mask_size_ok(int w, int h) { return w > 0 && h > 0 && int64_t(w) * int64_t(h) <= kMaxMaskPx; }

// Polygon(s), non-zero winding, anti-aliased (see the header note). The mask covers the polygons' bounding box cut to `clip`.
inline Mask poly_mask(const std::vector<Contour>& cs, Clip clip = Clip(), int sub = 16)
{
    Mask m;
    float minx = 1e30f, miny = 1e30f, maxx = -1e30f, maxy = -1e30f;
    for (const Contour& c : cs)
        for (const Pt& p : c) {
            if (!finite_pt(p)) return m;   // NaN, inf or far away: no shape
            minx = std::min(minx, p.x); maxx = std::max(maxx, p.x); miny = std::min(miny, p.y); maxy = std::max(maxy, p.y);
        }
    if (minx > maxx) return m;
    const int x0 = ifloor(minx, clip.x, clip.x + clip.w), x1 = iceil(maxx, clip.x, clip.x + clip.w);
    const int y0 = ifloor(miny, clip.y, clip.y + clip.h), y1 = iceil(maxy, clip.y, clip.y + clip.h);
    if (x1 <= x0 || y1 <= y0 || !mask_size_ok(x1 - x0, y1 - y0)) return m;
    sub = std::clamp(sub, 1, 64);
    m.make(x0, y0, x1 - x0, y1 - y0);
    struct E { float ax, ay, bx, by; int dir; };
    std::vector<E> es;
    for (const Contour& c : cs)
        for (size_t i = 0; i < c.size(); i++) {
            const Pt a = c[i], b = c[(i + 1) % c.size()];
            if (a.y == b.y) continue;
            es.push_back(a.y < b.y ? E{ a.x, a.y, b.x, b.y, 1 } : E{ b.x, b.y, a.x, a.y, -1 });
        }
    const float wt = 1.0f / float(sub);
    std::vector<float> diff(size_t(m.w) + 2), part(size_t(m.w) + 1);
    std::vector<std::pair<float, int>> xs;
    for (int j = 0; j < m.h; j++) {
        std::fill(diff.begin(), diff.end(), 0.0f); std::fill(part.begin(), part.end(), 0.0f);
        bool any = false;
        for (int s = 0; s < sub; s++) {
            const float ys = float(y0 + j) + (float(s) + 0.5f) * wt;
            xs.clear();
            for (const E& e : es) if (ys >= e.ay && ys < e.by) xs.push_back({ e.ax + (ys - e.ay) * (e.bx - e.ax) / (e.by - e.ay), e.dir });
            if (xs.size() < 2) continue;
            std::sort(xs.begin(), xs.end(), [](const auto& p, const auto& q) { return p.first < q.first; });
            int wind = 0;
            for (size_t k = 0; k + 1 < xs.size(); k++) {
                wind += xs[k].second;
                if (!wind) continue;
                const float l = std::max(xs[k].first - float(x0), 0.0f), r = std::min(xs[k + 1].first - float(x0), float(m.w));
                if (r <= l) continue;
                any = true;
                const int il = int(l), ir = int(r);
                if (il == ir) { part[size_t(il)] += (r - l) * wt; continue; }
                part[size_t(il)] += (float(il + 1) - l) * wt;
                diff[size_t(il) + 1] += wt; diff[size_t(ir)] -= wt;
                if (ir < m.w) part[size_t(ir)] += (r - float(ir)) * wt;
            }
        }
        if (!any) continue;
        float run = 0;
        float* row = &m.a[size_t(j) * m.w];
        for (int i = 0; i < m.w; i++) { run += diff[size_t(i)]; row[i] = std::clamp(run + part[size_t(i)], 0.0f, 1.0f); }
    }
    return m;
}
inline Mask poly_mask(const Contour& c, Clip clip = Clip()) { return poly_mask(std::vector<Contour>{ c }, clip); }

// The design's plate shape: bounding box (x, y, w, h), the top edge shifted right by `lean` * h: corners (x + s, y), (x + w, y),
// (x + w - s, y + h), (x, y + h) with s = lean * h (ui.para_pts). A row of the plate is w - s wide.
inline Contour para(float x, float y, float w, float h, float lean = kLean)
{
    const float s = lean * h;
    return { { x + s, y }, { x + w, y }, { x + w - s, y + h }, { x, y + h } };
}
inline Mask para_mask(float x, float y, float w, float h, float lean = kLean, Clip clip = Clip()) { return poly_mask(para(x, y, w, h, lean), clip); }
inline Mask rect_mask(float x, float y, float w, float h, Clip clip = Clip()) { return poly_mask(Contour{ { x, y }, { x + w, y }, { x + w, y + h }, { x, y + h } }, clip); }

inline float signed_area(const Contour& c)
{
    double s = 0;
    for (size_t i = 0; i < c.size(); i++) { const Pt a = c[i], b = c[(i + 1) % c.size()]; s += double(a.x) * b.y - double(b.x) * a.y; }
    return float(s / 2);
}
inline Contour reversed(Contour c) { std::reverse(c.begin(), c.end()); return c; }
// A convex polygon moved inwards by d px (outwards for d < 0): every edge's line shifted along its inner normal, corners re-intersected.
inline Contour inset(const Contour& c, float d)
{
    const size_t n = c.size();
    if (n < 3) return c;
    const float o = signed_area(c) >= 0 ? 1.0f : -1.0f;   // y down: positive area = clockwise on screen; the inner normal is (-dy, dx) * o
    std::vector<std::array<float, 3>> ln(n);              // a x + b y = k, with (a, b) the unit inner normal
    for (size_t i = 0; i < n; i++) {
        const Pt p = c[i], q = c[(i + 1) % n];
        float a = -(q.y - p.y) * o, b = (q.x - p.x) * o;
        const float L = std::sqrt(a * a + b * b);
        if (L <= 0) return c;
        a /= L; b /= L;
        ln[i] = { a, b, a * p.x + b * p.y + d };
    }
    Contour r(n);
    for (size_t i = 0; i < n; i++) {
        const auto& A = ln[(i + n - 1) % n];
        const auto& B = ln[i];
        const float det = A[0] * B[1] - A[1] * B[0];
        if (std::fabs(det) < 1e-6f) { r[i] = { c[i].x + A[0] * d, c[i].y + A[1] * d }; continue; }
        r[i] = { (A[2] * B[1] - A[1] * B[2]) / det, (A[0] * B[2] - A[2] * B[0]) / det };
    }
    return r;
}
// The band between a convex polygon and its inset by `width` (a rim inside the edge; width < 0: a rim outside it).
inline Mask ring_mask(const Contour& c, float width, Clip clip = Clip())
{
    const Contour in = inset(c, width);
    const bool cw = signed_area(c) >= 0;
    if (width >= 0) return poly_mask({ c, signed_area(in) >= 0 == cw ? reversed(in) : in }, clip);
    return poly_mask({ in, signed_area(c) >= 0 == (signed_area(in) >= 0) ? reversed(c) : c }, clip);
}
// An ellipse as a 96-gon (for soft fades and dots of larger size).
inline Contour ellipse(float cx, float cy, float rx, float ry, int n = 96)
{
    Contour c(size_t(std::max(n, 8)));
    for (size_t i = 0; i < c.size(); i++) { const float t = float(i) * 6.28318530718f / float(c.size()); c[i] = { cx + rx * std::cos(t), cy + ry * std::sin(t) }; }
    return c;
}

// ---- compositing -----------------------------------------------------------------------------------------------------------------------
inline void blend(float* d, float r, float g, float b, float a)   // premultiplied source over d
{
    const float k = 1.0f - a;
    d[0] = r + d[0] * k; d[1] = g + d[1] * k; d[2] = b + d[2] * k; d[3] = a + d[3] * k;
}
// Calls p(x, y, k, d) for every canvas pixel the mask (shifted by ox, oy) covers, k = coverage * alpha > 0, d = the canvas pixel.
template <class P> inline void each(Canvas& c, const Mask& m, float alpha, int ox, int oy, P&& p)
{
    if (m.empty() || !(alpha > 0)) return;
    const int x0 = std::max(m.x + ox, 0), x1 = std::min(m.x + ox + m.w, c.w), y0 = std::max(m.y + oy, 0), y1 = std::min(m.y + oy + m.h, c.h);
    if (x1 <= x0 || y1 <= y0) return;   // no pixel: no pointer is formed either
    for (int y = y0; y < y1; y++) {
        const float* mr = &m.a[size_t(y - m.y - oy) * m.w + size_t(x0 - m.x - ox)];
        float* d = &c.c[(size_t(y) * c.w + x0) * 4];
        for (int x = x0; x < x1; x++, mr++, d += 4) {
            const float k = *mr * alpha;
            if (k > 0) p(x, y, std::min(k, 1.0f), d);
        }
    }
}
inline void fill(Canvas& c, const Mask& m, Rgba col, float alpha = 1.0f, int ox = 0, int oy = 0)
{
    const float A = col.a, R = col.r / 255.0f * A, G = col.g / 255.0f * A, B = col.b / 255.0f * A;
    each(c, m, alpha, ox, oy, [&](int, int, float k, float* d) { blend(d, R * k, G * k, B * k, A * k); });
}
// A vertical gradient through the mask: t = 0 on canvas row y0, 1 on row y1 (rows between are linear; outside, the end colours).
inline void fill_vgrad(Canvas& c, const Mask& m, const Ramp& r, float y0, float y1, float alpha = 1.0f)
{
    if (m.empty()) return;
    std::vector<std::array<float, 4>> lut(size_t(m.h));
    for (int j = 0; j < m.h; j++) r.at(y1 != y0 ? (float(m.y + j) - y0) / (y1 - y0) : 0.0f, lut[size_t(j)].data());
    each(c, m, alpha, 0, 0, [&](int, int y, float k, float* d) { const float* s = lut[size_t(y - m.y)].data(); blend(d, s[0] * k, s[1] * k, s[2] * k, s[3] * k); });
}
// A horizontal gradient through the mask: t = 0 on canvas column x0, 1 on column x1.
inline void fill_hgrad(Canvas& c, const Mask& m, const Ramp& r, float x0, float x1, float alpha = 1.0f)
{
    if (m.empty()) return;
    std::vector<std::array<float, 4>> lut(size_t(m.w));
    for (int i = 0; i < m.w; i++) r.at(x1 != x0 ? (float(m.x + i) - x0) / (x1 - x0) : 0.0f, lut[size_t(i)].data());
    each(c, m, alpha, 0, 0, [&](int x, int, float k, float* d) { const float* s = lut[size_t(x - m.x)].data(); blend(d, s[0] * k, s[1] * k, s[2] * k, s[3] * k); });
}
// Rectangle gradients on whole pixels (as jpskin::Canvas::hgrad and Pillow's vgrad): the first row / column is stop 0, the last stop 1.
inline void vgrad(Canvas& c, int x, int y, int w, int h, const Ramp& r, float alpha = 1.0f)
{
    Mask m; m.make(std::max(x, 0), std::max(y, 0), int(std::min<int64_t>(int64_t(x) + w, c.w)) - std::max(x, 0), int(std::min<int64_t>(int64_t(y) + h, c.h)) - std::max(y, 0));
    std::fill(m.a.begin(), m.a.end(), 1.0f);
    fill_vgrad(c, m, r, float(y), float(y + std::max(h - 1, 0)), alpha);
}
inline void hgrad(Canvas& c, int x, int y, int w, int h, const Ramp& r, float alpha = 1.0f)
{
    Mask m; m.make(std::max(x, 0), std::max(y, 0), int(std::min<int64_t>(int64_t(x) + w, c.w)) - std::max(x, 0), int(std::min<int64_t>(int64_t(y) + h, c.h)) - std::max(y, 0));
    std::fill(m.a.begin(), m.a.end(), 1.0f);
    fill_hgrad(c, m, r, float(x), float(x + std::max(w - 1, 0)), alpha);
}
// A straight line from a to b, `width` px thick, anti-aliased, coloured along its length by `r` (t = 0 at a, 1 at b): the gold edge
// highlight (the plate's foot line, the sweep's hairlines) with gold_fade_ramp().
inline void edge_line(Canvas& c, Pt a, Pt b, float width, const Ramp& r, float alpha = 1.0f)
{
    if (!finite_pt(a) || !finite_pt(b) || !finite_all({ width })) return;
    const float dx = b.x - a.x, dy = b.y - a.y, L = std::sqrt(dx * dx + dy * dy);
    if (L <= 0 || width <= 0) return;
    const float ux = dx / L, uy = dy / L, nx = -uy * width / 2, ny = ux * width / 2;
    const Mask m = poly_mask(Contour{ { a.x + nx, a.y + ny }, { b.x + nx, b.y + ny }, { b.x - nx, b.y - ny }, { a.x - nx, a.y - ny } }, clip_of(c));
    float s[4];
    each(c, m, alpha, 0, 0, [&](int x, int y, float k, float* d) {
        r.at(((float(x) + 0.5f - a.x) * ux + (float(y) + 0.5f - a.y) * uy) / L, s);
        blend(d, s[0] * k, s[1] * k, s[2] * k, s[3] * k);
    });
}
// A rim `width` px wide just inside the polygon's edge (outside it for width < 0).
inline void rim(Canvas& c, const Contour& poly, float width, Rgba col, float alpha = 1.0f) { fill(c, ring_mask(poly, width, clip_of(c)), col, alpha); }

// ---- blur and shadows ------------------------------------------------------------------------------------------------------------------
// The three box radii whose repeated box blur approximates a Gaussian of `sigma` (the usual boxes-for-gauss rule).
inline std::array<int, 3> box_radii(float sigma)
{
    const float wi = std::sqrt(12.0f * sigma * sigma / 3.0f + 1.0f);
    int wl = int(std::floor(wi)); if (wl % 2 == 0) wl--;
    const int wu = wl + 2;
    const int m = int(std::lround((12.0f * sigma * sigma - 3.0f * wl * wl - 12.0f * wl - 9.0f) / (-4.0f * wl - 4.0f)));
    std::array<int, 3> r{};
    for (int i = 0; i < 3; i++) r[size_t(i)] = std::max(0, ((i < m ? wl : wu) - 1) / 2);
    return r;
}
inline void box_line(const float* in, float* out, int n, int stride, int r, std::vector<double>& P)
{
    P.resize(size_t(n) + 1);
    P[0] = 0;
    for (int i = 0; i < n; i++) P[size_t(i) + 1] = P[size_t(i)] + in[size_t(i) * stride];
    const double k = 1.0 / double(2 * r + 1);
    for (int i = 0; i < n; i++) out[size_t(i) * stride] = float((P[size_t(std::min(n, i + r + 1))] - P[size_t(std::max(0, i - r))]) * k);
}
// The mask blurred (zero outside it); the result is larger by the blur's reach on every side.
inline Mask blur(const Mask& m, float sigma)
{
    if (m.empty() || !(sigma >= 0.3f)) return m;
    const std::array<int, 3> r = box_radii(std::min(sigma, kMaxSigma));
    const int pad = r[0] + r[1] + r[2];
    if (!mask_size_ok(m.w + 2 * pad, m.h + 2 * pad)) return Mask();
    Mask o; o.make(m.x - pad, m.y - pad, m.w + 2 * pad, m.h + 2 * pad);
    for (int j = 0; j < m.h; j++) std::copy(&m.a[size_t(j) * m.w], &m.a[size_t(j) * m.w] + m.w, &o.a[size_t(j + pad) * o.w + pad]);
    std::vector<float> line(size_t(o.w)), src(o.a.size()), acc(size_t(o.w));
    std::vector<double> P;
    for (int pass = 0; pass < 3; pass++) {
        const int rr = r[size_t(pass)];
        if (rr == 0) continue;
        for (int j = 0; j < o.h; j++) {   // horizontal: prefix sums along the row
            float* row = &o.a[size_t(j) * o.w];
            std::copy(row, row + o.w, line.begin());
            box_line(line.data(), row, o.w, 1, rr, P);
        }
        // vertical: a running sum of the rows in the window, row by row (contiguous, so the compiler vectorizes it)
        src = o.a;
        std::fill(acc.begin(), acc.end(), 0.0f);
        const float k = 1.0f / float(2 * rr + 1);
        for (int j = 0; j <= std::min(rr, o.h - 1); j++) { const float* q = &src[size_t(j) * o.w]; for (int i = 0; i < o.w; i++) acc[size_t(i)] += q[i]; }
        for (int j = 0; j < o.h; j++) {
            float* out = &o.a[size_t(j) * o.w];
            for (int i = 0; i < o.w; i++) out[i] = acc[size_t(i)] * k;
            if (j + rr + 1 < o.h) { const float* q = &src[size_t(j + rr + 1) * o.w]; for (int i = 0; i < o.w; i++) acc[size_t(i)] += q[i]; }
            if (j - rr >= 0) { const float* q = &src[size_t(j - rr) * o.w]; for (int i = 0; i < o.w; i++) acc[size_t(i)] -= q[i]; }
        }
    }
    return o;
}
// The mask grown by r px (a square max filter, as Pillow's MaxFilter(2r + 1)): the focused tab's rim round its plate (round 3).
inline Mask dilate(const Mask& m, int r)
{
    if (m.empty() || r <= 0) return m;
    r = std::min(r, 64);   // O(r) per pixel: meant for rims of a few px
    if (!mask_size_ok(m.w + 2 * r, m.h + 2 * r)) return Mask();
    Mask t; t.make(m.x - r, m.y - r, m.w + 2 * r, m.h + 2 * r);
    for (int j = 0; j < m.h; j++)   // horizontal max into the grown buffer
        for (int i = -r; i < m.w + r; i++) {
            float v = 0;
            for (int k = std::max(0, i - r); k <= std::min(m.w - 1, i + r); k++) v = std::max(v, m.a[size_t(j) * m.w + k]);
            t.a[size_t(j + r) * t.w + size_t(i + r)] = v;
        }
    Mask o = t;
    for (int j = 0; j < t.h; j++)
        for (int i = 0; i < t.w; i++) {
            float v = 0;
            for (int k = std::max(0, j - r); k <= std::min(t.h - 1, j + r); k++) v = std::max(v, t.a[size_t(k) * t.w + i]);
            o.a[size_t(j) * o.w + i] = v;
        }
    return o;
}
// A box pass with the edge pixels repeated (no dark rim at the borders), on n values `stride` apart.
inline void box_clamp(const float* in, float* out, int n, int stride, int r, std::vector<double>& P)
{
    P.resize(size_t(n) + 1);
    P[0] = 0;
    for (int i = 0; i < n; i++) P[size_t(i) + 1] = P[size_t(i)] + in[size_t(i) * stride];
    const double k = 1.0 / double(2 * r + 1);
    for (int i = 0; i < n; i++) {
        const int lo = i - r, hi = i + r;
        double s = P[size_t(std::min(hi, n - 1)) + 1] - P[size_t(std::max(lo, 0))];
        if (lo < 0) s += double(-lo) * in[0];
        if (hi > n - 1) s += double(hi - (n - 1)) * in[size_t(n - 1) * stride];
        out[size_t(i) * stride] = float(s * k);
    }
}
// The whole canvas blurred (sigma in full-size px): the dimmed, blurred hub behind a loading or error dialog (round 3), done once when the
// dialog opens, off the render thread. It is worked at 1/down size (0 = automatic: sigma / 3, at most 8, so the small image keeps about
// 3 px of sigma) and scaled back up bilinearly, which a blur this wide cannot tell apart from a full-size one.
struct SmallBlur { int w = 0, h = 0, down = 1; std::vector<float> p; };   // premultiplied, w x h, 1/down of the source
inline SmallBlur small_blur(const Canvas& src, float sigma, int down)
{
    SmallBlur sb;
    sigma = std::min(sigma, kMaxSigma);
    if (down <= 0) down = std::clamp(int(sigma / 3.0f), 1, 8);
    const int w = std::max(1, (src.w + down - 1) / down), h = std::max(1, (src.h + down - 1) / down);
    const size_t rw = size_t(w) * 4;
    sb.w = w; sb.h = h; sb.down = down;
    std::vector<float>& p = sb.p;
    p.assign(rw * size_t(h), 0.0f);
    std::vector<int> xi(size_t(src.w));
    std::vector<float> xn(size_t(w), 0.0f);
    for (int x = 0; x < src.w; x++) { xi[size_t(x)] = (x / down) * 4; xn[size_t(x / down)] += 1.0f; }
    for (int y = 0; y < h; y++) {   // box-average down: whole source rows added into one small row
        float* acc = &p[size_t(y) * rw];
        const int y0 = y * down, y1 = std::min(src.h, y0 + down);
        for (int yy = y0; yy < y1; yy++) {
            const float* q = &src.c[size_t(yy) * src.w * 4];
            for (int x = 0; x < src.w; x++, q += 4) { float* d = acc + xi[size_t(x)]; d[0] += q[0]; d[1] += q[1]; d[2] += q[2]; d[3] += q[3]; }
        }
        for (int x = 0; x < w; x++) { const float k = 1.0f / (xn[size_t(x)] * float(y1 - y0)); for (int c = 0; c < 4; c++) acc[size_t(x) * 4 + c] *= k; }
    }
    const std::array<int, 3> r = box_radii(sigma / float(down));
    std::vector<float> row(rw), src2(p.size()), acc(rw);
    std::vector<double> P;
    for (int pass = 0; pass < 3; pass++) {
        const int rr = r[size_t(pass)];
        if (rr == 0) continue;
        for (int y = 0; y < h; y++) {   // horizontal, the 4 channels interleaved
            float* q = &p[size_t(y) * rw];
            std::copy(q, q + rw, row.begin());
            for (int ch = 0; ch < 4; ch++) box_clamp(row.data() + ch, q + ch, w, 4, rr, P);
        }
        // vertical: a running sum of whole rows, the edge rows repeated
        src2 = p;
        auto R = [&](int y) { return &src2[size_t(std::clamp(y, 0, h - 1)) * rw]; };
        std::fill(acc.begin(), acc.end(), 0.0f);
        for (int y = -rr; y <= rr; y++) { const float* q = R(y); for (size_t i = 0; i < rw; i++) acc[i] += q[i]; }
        const float k = 1.0f / float(2 * rr + 1);
        for (int y = 0; y < h; y++) {
            float* out = &p[size_t(y) * rw];
            for (size_t i = 0; i < rw; i++) out[i] = acc[i] * k;
            const float* add = R(y + rr + 1);
            const float* sub = R(y - rr);
            for (size_t i = 0; i < rw; i++) acc[i] += add[i] - sub[i];
        }
    }
    return sb;
}
// Bilinear up from the small image: calls put(x, y, rgba premultiplied) for every pixel of a W x H picture, row by row.
template <class Put> inline void small_up(const SmallBlur& sb, int W, int H, Put&& put)
{
    const int w = sb.w, h = sb.h, down = sb.down;
    const size_t rw = size_t(w) * 4;
    const std::vector<float>& p = sb.p;
    std::vector<int> ix(static_cast<size_t>(W));
    std::vector<float> fx(static_cast<size_t>(W));
    for (int x = 0; x < W; x++) {
        const float u = std::clamp((float(x) + 0.5f) / float(down) - 0.5f, 0.0f, float(w - 1));
        ix[size_t(x)] = std::min(int(u), std::max(w - 2, 0)); fx[size_t(x)] = w > 1 ? u - float(ix[size_t(x)]) : 0.0f;
    }
    std::vector<float> line(rw + 4, 0.0f);
    for (int y = 0; y < H; y++) {
        const float v = std::clamp((float(y) + 0.5f) / float(down) - 0.5f, 0.0f, float(h - 1));
        const int iy = int(v), jy = std::min(iy + 1, h - 1);
        const float fy = v - float(iy);
        const float* a = &p[size_t(iy) * rw];
        const float* b = &p[size_t(jy) * rw];
        for (size_t i = 0; i < rw; i++) line[i] = a[i] + (b[i] - a[i]) * fy;
        if (w == 1) for (int c = 0; c < 4; c++) line[4 + size_t(c)] = line[size_t(c)];
        for (int x = 0; x < W; x++) {
            const float* l = &line[size_t(ix[size_t(x)]) * 4];
            const float f = fx[size_t(x)];
            put(x, y, l[0] + (l[4] - l[0]) * f, l[1] + (l[5] - l[1]) * f, l[2] + (l[6] - l[2]) * f, l[3] + (l[7] - l[3]) * f);
        }
    }
}
inline Canvas blur_canvas(const Canvas& src, float sigma, int down = 0)
{
    Canvas o;
    if (src.w <= 0 || src.h <= 0 || src.c.size() != size_t(src.w) * size_t(src.h) * 4) return o;
    if (!(sigma > 0)) { o = src; return o; }
    const SmallBlur sb = small_blur(src, sigma, down);
    o.w = src.w; o.h = src.h; o.c.resize(src.c.size());
    small_up(sb, src.w, src.h, [&o](int x, int y, float r, float g, float b, float a) {
        float* d = &o.c[(size_t(y) * o.w + x) * 4]; d[0] = r; d[1] = g; d[2] = b; d[3] = a;
    });
    return o;
}
// The same blur written straight into the overlay's RGBA8 (a quarter of the memory traffic of a float canvas), the colour times
// (1 - dim): the dialog's dimmed, blurred hub in one pass. This is the cheap path; blur_canvas is for further compositing.
inline bool blur_rgba(const Canvas& src, float sigma, std::vector<uint8_t>& out, float dim = 0.0f, int down = 0)
{
    if (src.w <= 0 || src.h <= 0 || src.c.size() != size_t(src.w) * size_t(src.h) * 4) return false;
    const SmallBlur sb = small_blur(src, sigma > 0 ? sigma : 0.5f, sigma > 0 ? down : 1);
    const float k = 1.0f - std::clamp(std::isfinite(dim) ? dim : 0.0f, 0.0f, 1.0f);
    out.resize(size_t(src.w) * size_t(src.h) * 4);
    small_up(sb, src.w, src.h, [&](int x, int y, float r, float g, float b, float a) {
        uint8_t* d = &out[(size_t(y) * src.w + x) * 4];
        const float ia = a > 0 ? k / a : 0.0f;
        d[0] = uint8_t(std::clamp(r * ia, 0.0f, 1.0f) * 255.0f + 0.5f); d[1] = uint8_t(std::clamp(g * ia, 0.0f, 1.0f) * 255.0f + 0.5f);
        d[2] = uint8_t(std::clamp(b * ia, 0.0f, 1.0f) * 255.0f + 0.5f); d[3] = uint8_t(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    });
    return true;
}
// One blurred mask per key, kept while the page is open (clear() at page close). para(): a parallelogram at the origin, so a shadow of
// any plate of that size is one lookup and one shifted fill.
class ShadowCache {
public:
    const Mask& get(const std::string& key, const std::function<Mask()>& make)
    {
        auto it = m_.find(key);
        if (it == m_.end()) { it = m_.emplace(key, make()).first; builds_++; }
        return it->second;
    }
    const Mask& para(float w, float h, float lean, float sigma)
    {
        char k[96];
        std::snprintf(k, sizeof k, "para %.2f %.2f %.4f %.2f", w, h, lean, sigma);
        return get(k, [=] { return blur(para_mask(0, 0, w, h, lean), sigma); });
    }
    void clear() { m_.clear(); }
    size_t size() const { return m_.size(); }
    int builds() const { return builds_; }
private:
    std::map<std::string, Mask> m_;
    int builds_ = 0;
};
// A soft drop shadow: the blurred mask drawn at (x + dx, y + dy) (rounded to whole pixels), in `col` at `alpha`.
inline void shadow(Canvas& c, const Mask& blurred, float x, float y, Rgba col, float alpha)
{
    fill(c, blurred, col, alpha, int(std::lround(x)), int(std::lround(y)));
}

// ---- screentone ------------------------------------------------------------------------------------------------------------------------
// Dots of radius r on a staggered grid (`step` px apart; every other row shifted by step / 2), anti-aliased discs at alpha, in the
// rectangle (x, y, w, h), optionally only inside `m` and weighted by `weight` (both canvas-space masks). The grid is anchored to the
// canvas origin: dot centres sit on pixel centres (k * step + off, j * step), off = step / 2 on odd j.
class Halftone {
public:
    Halftone(int step = 6, float r = 1.0f) : step_(std::clamp(step, 2, 256)), r_(std::isfinite(r) ? std::clamp(r, 0.0f, 256.0f) : 1.0f)
    {
        tile_.assign(size_t(step_) * size_t(2 * step_), 0.0f);
        for (int ty = 0; ty < 2 * step_; ty++)
            for (int tx = 0; tx < step_; tx++) {
                float cov = 0;
                for (int j = -1; j <= 2; j++) {
                    const float off = (((j % 2) + 2) % 2) ? step_ / 2.0f : 0.0f;
                    for (int k = -1; k <= 2; k++) {
                        const float dx = float(tx) - (float(k * step_) + off), dy = float(ty) - float(j * step_);
                        cov = std::max(cov, std::clamp(r_ + 0.5f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f));
                    }
                }
                tile_[size_t(ty) * step_ + tx] = cov;
            }
    }
    float at(int X, int Y) const { return tile_[size_t(((Y % (2 * step_)) + 2 * step_) % (2 * step_)) * step_ + size_t(((X % step_) + step_) % step_)]; }
    float density() const { double s = 0; for (float v : tile_) s += v; return float(s / double(tile_.size())); }   // mean coverage
    // weight is read shifted by (wox, woy): a mask cached at the origin (ShadowCache) serves a plate anywhere
    void draw(Canvas& c, int x, int y, int w, int h, Rgba col, float alpha, const Mask* m = nullptr, const Mask* weight = nullptr, int wox = 0,
              int woy = 0) const
    {
        const float A = col.a * alpha, R = col.r / 255.0f * A, G = col.g / 255.0f * A, B = col.b / 255.0f * A;
        const int x0 = std::max(x, 0), x1 = int(std::min<int64_t>(int64_t(x) + w, c.w)), y0 = std::max(y, 0), y1 = int(std::min<int64_t>(int64_t(y) + h, c.h));
        if (x1 <= x0 || y1 <= y0 || !(A > 0)) return;   // nothing to draw: no pointer is formed
        for (int Y = y0; Y < y1; Y++) {
            const float* trow = &tile_[size_t(Y % (2 * step_)) * step_];
            float* d = &c.c[(size_t(Y) * c.w + x0) * 4];
            for (int X = x0; X < x1; X++, d += 4) {
                float k = trow[X % step_];
                if (k <= 0) continue;
                if (m) k *= m->at(X, Y);
                if (weight) k *= weight->at(X - wox, Y - woy);
                if (k > 0) blend(d, R * k, G * k, B * k, A * k);
            }
        }
    }
    int step() const { return step_; }
private:
    int step_;
    float r_;
    std::vector<float> tile_;
};

// ---- pictures ------------------------------------------------------------------------------------------------------------------------
// Tint: the colour is multiplied by (r, g, b), then mixed towards `to` by `mix` (0 = none, 1 = a flat silhouette in `to`, alpha kept).
struct Tint { float r = 1, g = 1, b = 1; Rgba to{}; float mix = 0; };
inline void tint_px(const Tint& t, float s[4])
{
    s[0] *= t.r; s[1] *= t.g; s[2] *= t.b;
    if (t.mix > 0) {
        s[0] += (t.to.r / 255.0f * s[3] - s[0]) * t.mix; s[1] += (t.to.g / 255.0f * s[3] - s[1]) * t.mix; s[2] += (t.to.b / 255.0f * s[3] - s[2]) * t.mix;
    }
}
// src rect (sx, sy, sw, sh) of `im` stretched onto the dst rect, bilinear on premultiplied values and clamped inside the src rect (as
// jpskin::Canvas::image), times alpha, tinted, mirrored when flip_x, and only inside `m` when given (an art window's alpha ramp, a panel).
inline void image(Canvas& c, const Image& im, float sx, float sy, float sw, float sh, float dx, float dy, float dw, float dh, float alpha,
                  const Tint& t = Tint(), const Mask* m = nullptr, bool flip_x = false)
{
    if (!im.ok() || !finite_all({ sx, sy, sw, sh, dx, dy, dw, dh, alpha }) || dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0 || alpha <= 0) return;
    sx = std::clamp(sx, 0.0f, float(im.w - 1)); sy = std::clamp(sy, 0.0f, float(im.h - 1));
    sw = std::min(sw, float(im.w) - sx); sh = std::min(sh, float(im.h) - sy);
    int x0 = ifloor(dx, 0, c.w), x1 = iceil(double(dx) + dw, 0, c.w);
    int y0 = ifloor(dy, 0, c.h), y1 = iceil(double(dy) + dh, 0, c.h);
    if (m) { x0 = std::max(x0, m->x); x1 = std::min(x1, m->x + m->w); y0 = std::max(y0, m->y); y1 = std::min(y1, m->y + m->h); }
    if (x1 <= x0 || y1 <= y0) return;
    const float lo_x = sx, hi_x = sx + sw - 1, lo_y = sy, hi_y = sy + sh - 1;
    std::vector<int> ix(size_t(x1 - x0)), jx(ix.size());
    std::vector<float> fx(ix.size());
    for (int x = x0; x < x1; x++) {
        float f = (float(x) + 0.5f - dx) / dw;
        if (flip_x) f = 1.0f - f;
        const float u = std::clamp(sx + f * sw - 0.5f, lo_x, std::max(lo_x, hi_x));
        const int i = std::min(int(u), im.w - 1);
        ix[size_t(x - x0)] = i; jx[size_t(x - x0)] = std::min(i + 1, std::min(int(hi_x), im.w - 1)); fx[size_t(x - x0)] = u - float(i);
    }
    auto pm = [&im](int x, int y, float o[4]) {
        const uint8_t* p = &im.px[(size_t(y) * im.w + x) * 4];
        const float a = p[3] / 255.0f;
        o[0] = p[0] / 255.0f * a; o[1] = p[1] / 255.0f * a; o[2] = p[2] / 255.0f * a; o[3] = a;
    };
    for (int y = y0; y < y1; y++) {
        const float v = std::clamp(sy + (float(y) + 0.5f - dy) / dh * sh - 0.5f, lo_y, std::max(lo_y, hi_y));
        const int iy = std::min(int(v), im.h - 1), jy = std::min(iy + 1, std::min(int(hi_y), im.h - 1));
        const float fy = v - float(iy);
        float* d = &c.c[(size_t(y) * c.w + x0) * 4];
        for (int x = x0; x < x1; x++, d += 4) {
            float k = alpha;
            if (m) { k *= m->a[size_t(y - m->y) * m->w + size_t(x - m->x)]; if (k <= 0) continue; }
            const size_t q = size_t(x - x0);
            float a[4], b[4], e[4], f[4], s[4];
            pm(ix[q], iy, a); pm(jx[q], iy, b); pm(ix[q], jy, e); pm(jx[q], jy, f);
            for (int n = 0; n < 4; n++) s[n] = (a[n] * (1 - fx[q]) + b[n] * fx[q]) * (1 - fy) + (e[n] * (1 - fx[q]) + f[n] * fx[q]) * fy;
            if (s[3] <= 0) continue;
            tint_px(t, s);
            k = std::min(k, 1.0f);
            blend(d, s[0] * k, s[1] * k, s[2] * k, s[3] * k);
        }
    }
}
inline void image(Canvas& c, const Image& im, float dx, float dy, float dw, float dh, float alpha, const Tint& t = Tint(), const Mask* m = nullptr,
                  bool flip_x = false)
{
    image(c, im, 0, 0, float(im.w), float(im.h), dx, dy, dw, dh, alpha, t, m, flip_x);
}
// The alpha of `im` stretched onto the dst rect (nearest sample) as a mask: the silhouette of a piece of art, for its drop shadow.
inline Mask alpha_mask(const Image& im, float dx, float dy, float dw, float dh, Clip clip = Clip())
{
    Mask m;
    if (!im.ok() || !finite_all({ dx, dy, dw, dh }) || dw <= 0 || dh <= 0) return m;
    const int x0 = ifloor(dx, clip.x, clip.x + clip.w), x1 = iceil(double(dx) + dw, clip.x, clip.x + clip.w);
    const int y0 = ifloor(dy, clip.y, clip.y + clip.h), y1 = iceil(double(dy) + dh, clip.y, clip.y + clip.h);
    if (x1 <= x0 || y1 <= y0 || !mask_size_ok(x1 - x0, y1 - y0)) return m;
    m.make(x0, y0, x1 - x0, y1 - y0);
    for (int y = y0; y < y1; y++) {
        const int iy = int(std::clamp((float(y) + 0.5f - dy) / dh * float(im.h), 0.0f, float(im.h - 1)));
        for (int x = x0; x < x1; x++) {
            const int ix = int(std::clamp((float(x) + 0.5f - dx) / dw * float(im.w), 0.0f, float(im.w - 1)));
            m.a[size_t(y - y0) * m.w + size_t(x - x0)] = im.px[(size_t(iy) * im.w + ix) * 4 + 3] / 255.0f;
        }
    }
    return m;
}
// A canvas drawn 1:1 onto another at (x, y) (premultiplied over), times alpha, tinted: a cached backdrop or plate under the live parts.
inline void blit(Canvas& d, const Canvas& s, int x, int y, float alpha = 1.0f, const Tint& t = Tint())
{
    const int x0 = std::max(x, 0), x1 = int(std::min<int64_t>(int64_t(x) + s.w, d.w)), y0 = std::max(y, 0), y1 = int(std::min<int64_t>(int64_t(y) + s.h, d.h));
    if (x1 <= x0 || y1 <= y0) return;   // nothing overlaps: no pointer is formed
    const bool plain = t.r == 1 && t.g == 1 && t.b == 1 && t.mix <= 0 && alpha >= 1;
    for (int Y = y0; Y < y1; Y++) {
        const float* sp = &s.c[(size_t(Y - y) * s.w + size_t(x0 - x)) * 4];
        float* dp = &d.c[(size_t(Y) * d.w + x0) * 4];
        for (int X = x0; X < x1; X++, sp += 4, dp += 4) {
            if (sp[3] <= 0) continue;
            if (plain) { blend(dp, sp[0], sp[1], sp[2], sp[3]); continue; }
            float q[4] = { sp[0], sp[1], sp[2], sp[3] };
            tint_px(t, q);
            const float k = std::min(alpha, 1.0f);
            blend(dp, q[0] * k, q[1] * k, q[2] * k, q[3] * k);
        }
    }
}

// ---- tone filters ----------------------------------------------------------------------------------------------------------------------
inline float luma(float r, float g, float b) { return 0.299f * r + 0.587f * g + 0.114f * b; }   // Pillow's "L" weights
// lum 0..1 -> the colour of a dark / mid / light ramp (ImageOps.colorize with a mid point at 0.5), straight 0..1
inline void colorize(float L, Rgba dark, Rgba mid, Rgba light, float o[3])
{
    const Rgba& a = L < 0.5f ? dark : mid;
    const Rgba& b = L < 0.5f ? mid : light;
    const float u = std::clamp(L < 0.5f ? L * 2 : L * 2 - 1, 0.0f, 1.0f);
    o[0] = (a.r + (b.r - a.r) * u) / 255.0f; o[1] = (a.g + (b.g - a.g) * u) / 255.0f; o[2] = (a.b + (b.b - a.b) * u) / 255.0f;
}
// Duotone of a canvas region (only inside `m` when given): every pixel's luminance onto the dark / mid / light ramp, mixed in by amount;
// alpha kept. The round-2 "black-gold duotone" backdrop is (08080a, 2a2410, 6e5618).
inline void duotone(Canvas& c, int x, int y, int w, int h, Rgba dark, Rgba mid, Rgba light, float amount = 1.0f, const Mask* m = nullptr)
{
    const int x0 = std::max(x, 0), x1 = int(std::min<int64_t>(int64_t(x) + w, c.w)), y0 = std::max(y, 0), y1 = int(std::min<int64_t>(int64_t(y) + h, c.h));
    for (int Y = y0; Y < y1; Y++)
        for (int X = x0; X < x1; X++) {
            float* d = &c.c[(size_t(Y) * c.w + X) * 4];
            if (d[3] <= 0) continue;
            const float k = amount * (m ? m->at(X, Y) : 1.0f);
            if (k <= 0) continue;
            float o[3];
            colorize(luma(d[0], d[1], d[2]) / d[3], dark, mid, light, o);
            for (int n = 0; n < 3; n++) d[n] += (o[n] * d[3] - d[n]) * k;
        }
}
// Darken a region: colour times (1 - k * coverage).
inline void darken(Canvas& c, int x, int y, int w, int h, float k, const Mask* m = nullptr)
{
    const int x0 = std::max(x, 0), x1 = int(std::min<int64_t>(int64_t(x) + w, c.w)), y0 = std::max(y, 0), y1 = int(std::min<int64_t>(int64_t(y) + h, c.h));
    for (int Y = y0; Y < y1; Y++)
        for (int X = x0; X < x1; X++) {
            const float f = 1.0f - std::clamp(k * (m ? m->at(X, Y) : 1.0f), 0.0f, 1.0f);
            float* d = &c.c[(size_t(Y) * c.w + X) * 4];
            d[0] *= f; d[1] *= f; d[2] *= f;
        }
}
// A panel's art toned for the manga page (frame.tone): the picture over white paper, to grey, stretched so `cutoff` of the pixels clip at
// each end (ImageOps.autocontrast), then colourised. Returns an opaque picture of the src rect (sx, sy, sw, sh), mirrored when flip_x.
inline Image tone_image(const Image& im, int sx, int sy, int sw, int sh, Rgba dark, Rgba mid, Rgba light, float cutoff = 0.01f, bool flip_x = false)
{
    Image o;
    if (!im.ok()) return o;
    sx = std::clamp(sx, 0, im.w - 1); sy = std::clamp(sy, 0, im.h - 1);
    sw = std::clamp(sw, 1, im.w - sx); sh = std::clamp(sh, 1, im.h - sy);
    std::vector<uint8_t> L(size_t(sw) * size_t(sh));
    uint32_t hist[256] = {};
    for (int y = 0; y < sh; y++)
        for (int x = 0; x < sw; x++) {
            const uint8_t* p = &im.px[(size_t(sy + y) * im.w + size_t(sx + x)) * 4];
            const float a = p[3] / 255.0f;
            const float r = p[0] * a + 255.0f * (1 - a), g = p[1] * a + 255.0f * (1 - a), b = p[2] * a + 255.0f * (1 - a);
            const uint8_t l = uint8_t(std::clamp(luma(r, g, b) + 0.5f, 0.0f, 255.0f));
            L[size_t(y) * sw + x] = l; hist[l]++;
        }
    const uint64_t n = L.size(), cut = uint64_t(double(n) * std::clamp(cutoff, 0.0f, 0.49f));
    int lo = 0, hi = 255;
    for (uint64_t acc = 0; lo < 255 && acc + hist[lo] <= cut; lo++) acc += hist[lo];
    for (uint64_t acc = 0; hi > 0 && acc + hist[hi] <= cut; hi--) acc += hist[hi];
    o.w = sw; o.h = sh; o.px.resize(size_t(sw) * size_t(sh) * 4);
    for (int y = 0; y < sh; y++)
        for (int x = 0; x < sw; x++) {
            const float l = hi > lo ? std::clamp((float(L[size_t(y) * sw + x]) - lo) / float(hi - lo), 0.0f, 1.0f) : float(L[size_t(y) * sw + x]) / 255.0f;
            float col[3];
            colorize(l, dark, mid, light, col);
            uint8_t* d = &o.px[(size_t(y) * sw + size_t(flip_x ? sw - 1 - x : x)) * 4];
            for (int k = 0; k < 3; k++) d[k] = uint8_t(col[k] * 255.0f + 0.5f);
            d[3] = 255;
        }
    return o;
}

}  // namespace jpui

#endif
