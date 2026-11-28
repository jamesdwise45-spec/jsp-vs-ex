// ENHANCEMENT (online menu drawing groundwork; nothing calls it yet): text for the online pages, drawn into a jpskin::Canvas.
//   - The port's own heavy-italic font (menu_font.jmf, made by installer/tools/menu_font_art.py from Fira Sans Heavy Italic, SIL OFL; the
//     overlay draws the same file) read port-side, so a label can take a vertical gold gradient fill (the design's titles and labels), a
//     dark rim and a soft or hard shadow: heavy_text().
//   - Fitting: ellipsize() cuts a string to a width with "..."; heavy_box() / body_box() place a line in a box, left, right or centred
//     (body_box uses the game's own system font, jpart::Font).
// ASCII only: both fonts carry printable ASCII 0x20-0x7E. ascii() turns anything else into '?' (one per UTF-8 sequence), and the draw calls
// apply it, so a player name with accents prints with '?' marks and never with stray bytes.
// Header only and pure (no Windows, toolkit or game calls); host-tested by installer/tools/ui_skin_test.cpp with a synthetic .jmf.
//
// menu_font.jmf (little endian; the format of menu_font_art.py): 10 x u32 header {'JMF1', atlas_w, atlas_h, nstyles, first, count, cell_h,
// baseline, style_stride, cap}, count x 8 x u16 glyph records {x, y, w, pen_x (signed), advance (1/16 px), 0, 0, 0}, then the straight
// RGBA8 atlas. Plane s of a glyph is its cell at y + s * style_stride; plane 2 = the "off" rim (black), plane 3 = the "off" body. A file
// with fewer than 6 planes has only the merged style 0: heavy_text then uses it as the body, with no separate rim.
#ifndef JSP_UI_TEXT_H
#define JSP_UI_TEXT_H

#include "jsp_ui_draw.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace jpui {

inline std::string ascii(const std::string& s)
{
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        const unsigned char c = (unsigned char)s[i];
        if (c >= 0x20 && c < 0x7F) { o += char(c); continue; }
        o += '?';
        if (c >= 0xC0) while (i + 1 < s.size() && ((unsigned char)s[i + 1] & 0xC0) == 0x80) i++;   // the rest of a UTF-8 sequence
    }
    return o;
}

// s cut to `max_w` (as measured by width(string)) with "..." at the end when cut, trailing spaces dropped; "" when not even "x..." fits.
template <class W> inline std::string ellipsize(const std::string& s, float max_w, W&& width)
{
    if (width(s) <= max_w) return s;
    std::string t = s;
    while (!t.empty() && width(t + "...") > max_w) t.pop_back();
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t.empty() ? std::string() : t + "...";
}

enum Align { LEFT, RIGHT, CENTER };

struct Jmf {
    Image atlas;
    int nst = 0, first = 0, count = 0, cell_h = 0, base = 0, stride = 0, cap = 0;
    std::vector<uint16_t> tab;   // count x 8
    bool ok() const { return atlas.ok() && count > 0 && cell_h > 0 && tab.size() == size_t(count) * 8; }
    bool planes() const { return nst >= 6; }
    // the glyph record of ch ('?' when the font has no ch); an all-zero record (no cell, no advance) for an empty or refused font
    const uint16_t* glyph(unsigned char ch) const
    {
        static const uint16_t none[8] = {};
        if (!ok()) return none;
        int i = int(ch) - first;
        if (i < 0 || i >= count) i = '?' - first;
        if (i < 0 || i >= count) i = 0;
        return &tab[size_t(i) * 8];
    }
    float width(const std::string& s, float scale) const
    {
        if (!ok()) return 0;
        float w = 0;
        for (unsigned char ch : ascii(s)) w += glyph(ch)[4] / 16.0f;
        return w * scale;
    }
};
// Parses a .jmf in memory; every size and glyph cell is checked against the bytes before use.
inline bool jmf_parse(const std::vector<uint8_t>& b, Jmf& f, std::string* why = nullptr)
{
    auto fail = [why](const char* m) { if (why) *why = m; return false; };
    f = Jmf();
    if (b.size() < 40 || std::memcmp(b.data(), "JMF1", 4) != 0) return fail("not a JMF1 file");
    auto u32 = [&b](size_t o) { return uint32_t(b[o]) | uint32_t(b[o + 1]) << 8 | uint32_t(b[o + 2]) << 16 | uint32_t(b[o + 3]) << 24; };
    const uint32_t aw = u32(4), ah = u32(8), ns = u32(12), first = u32(16), count = u32(20), ch = u32(24), base = u32(28), stride = u32(32), cap = u32(36);
    if (aw == 0 || ah == 0 || aw > 4096 || ah > 4096) return fail("atlas size out of range");   // at most 64 MB of atlas
    if (ns == 0 || ns > 16 || count == 0 || count > 256 || first > 255 || first + count > 256) return fail("glyph range out of range");
    if (ch == 0 || ch > 512 || base > ch || cap == 0 || cap > ch || stride == 0 || uint64_t(stride) * (ns - 1) + ch > ah) return fail("cell layout out of range");
    const size_t tab_n = size_t(count) * 8, need = 40 + tab_n * 2 + size_t(aw) * ah * 4;
    if (b.size() != need) return fail("file size does not match its header");
    f.tab.resize(tab_n);
    for (size_t i = 0; i < tab_n; i++) f.tab[i] = uint16_t(b[40 + i * 2] | b[40 + i * 2 + 1] << 8);
    for (uint32_t g = 0; g < count; g++) {
        const uint16_t* m = &f.tab[size_t(g) * 8];
        if (m[2] && (uint32_t(m[0]) + m[2] > aw || uint32_t(m[1]) + uint64_t(stride) * (ns - 1) + ch > ah)) { f = Jmf(); return fail("glyph cell outside the atlas"); }
    }
    f.atlas.w = int(aw); f.atlas.h = int(ah);
    f.atlas.px.assign(b.begin() + long(40 + tab_n * 2), b.end());
    f.nst = int(ns); f.first = int(first); f.count = int(count); f.cell_h = int(ch); f.base = int(base); f.stride = int(stride); f.cap = int(cap);
    return true;
}
inline bool jmf_load(const std::string& path, Jmf& f, std::string* why = nullptr)
{
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) { if (why) *why = "not found"; return false; }
    std::vector<uint8_t> b;
    uint8_t buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, fp)) > 0;) { b.insert(b.end(), buf, buf + n); if (b.size() > (65u << 20)) break; }   // > any valid file
    std::fclose(fp);
    return jmf_parse(b, f, why);
}

struct HeavyStyle {
    Ramp fill = gold_ramp();      // vertical, t = 0 at the cap top and 1 just under the baseline; Ramp::flat for one colour
    Rgba rim{ 10, 10, 12, 1.0f }; // the font's own rim plane, in this colour (a = 0: no rim)
    float shadow_dx = 0, shadow_dy = 0, shadow_blur = 0;   // a shadow of the whole label (rim and body), blurred by sigma px (0 = hard)
    Rgba shadow{ 0, 0, 0, 0.0f }; // a = 0: no shadow
};
inline HeavyStyle gold_title() { HeavyStyle s; s.shadow_dx = 3; s.shadow_dy = 4; s.shadow_blur = 2; s.shadow = { 0, 0, 0, 0.7f }; return s; }

// The coverage of `s` in the heavy font, plane `pl`, pen at (x, base): glyph cells sampled bilinearly at `scale`, combined as alpha-over.
inline Mask jmf_mask(const Jmf& f, float x, float base, const std::string& s, float scale, int pl, Clip clip = Clip())
{
    Mask m;
    // plane `pl` must exist in this file (0..nstyles-1); scale and position must be sane numbers
    if (!f.ok() || pl < 0 || pl >= f.nst || s.empty() || !finite_all({ x, base, scale }) || scale <= 0 || scale > 64) return m;
    const std::string t = ascii(s);
    float pen = x, lo = 1e30f, hi = -1e30f;
    for (unsigned char ch : t) {
        const uint16_t* g = f.glyph(ch);
        if (g[2]) { const float gx = pen - int16_t(g[3]) * scale; lo = std::min(lo, gx); hi = std::max(hi, gx + g[2] * scale); }
        pen += g[4] / 16.0f * scale;
    }
    if (lo > hi) return m;
    const float top = base - f.base * scale;
    const int x0 = ifloor(lo, clip.x, clip.x + clip.w), x1 = iceil(hi, clip.x, clip.x + clip.w);
    const int y0 = ifloor(top, clip.y, clip.y + clip.h), y1 = iceil(double(top) + f.cell_h * scale, clip.y, clip.y + clip.h);
    if (x1 <= x0 || y1 <= y0 || !mask_size_ok(x1 - x0, y1 - y0)) return m;
    m.make(x0, y0, x1 - x0, y1 - y0);
    pen = x;
    for (unsigned char ch : t) {
        const uint16_t* g = f.glyph(ch);
        const float gx = pen - int16_t(g[3]) * scale;
        pen += g[4] / 16.0f * scale;
        if (!g[2]) continue;
        const int cx = g[0], cy = g[1] + pl * f.stride, cw = g[2], chh = f.cell_h;
        const int X0 = ifloor(gx, m.x, m.x + m.w), X1 = iceil(double(gx) + cw * scale, m.x, m.x + m.w);
        const int Y0 = ifloor(top, m.y, m.y + m.h), Y1 = iceil(double(top) + chh * scale, m.y, m.y + m.h);
        if (X1 <= X0 || Y1 <= Y0) continue;
        for (int Y = Y0; Y < Y1; Y++) {
            const float v = std::clamp((float(Y) + 0.5f - top) / scale - 0.5f, 0.0f, float(chh - 1));
            const int iy = int(v), jy = std::min(iy + 1, chh - 1);
            const float fy = v - float(iy);
            const uint8_t* r0 = &f.atlas.px[(size_t(cy + iy) * f.atlas.w + cx) * 4];
            const uint8_t* r1 = &f.atlas.px[(size_t(cy + jy) * f.atlas.w + cx) * 4];
            float* row = &m.a[size_t(Y - m.y) * m.w];
            for (int X = X0; X < X1; X++) {
                const float u = std::clamp((float(X) + 0.5f - gx) / scale - 0.5f, 0.0f, float(cw - 1));
                const int ix = int(u), jx = std::min(ix + 1, cw - 1);
                const float fx = u - float(ix);
                const float a = ((r0[ix * 4 + 3] * (1 - fx) + r0[jx * 4 + 3] * fx) * (1 - fy) + (r1[ix * 4 + 3] * (1 - fx) + r1[jx * 4 + 3] * fx) * fy) / 255.0f;
                float& d = row[X - m.x];
                d = a + d * (1 - a);
            }
        }
    }
    return m;
}
// Heavy-italic text with its pen at x and its baseline at `base`; returns the advance width. Order: shadow, rim, body (as the overlay's
// two-pass blit: no rim covers a neighbour's body).
inline float heavy_text(Canvas& c, const Jmf& f, float x, float base, const std::string& s, float scale, const HeavyStyle& st = HeavyStyle(),
                        float alpha = 1.0f)
{
    if (!f.ok()) return 0;
    const Clip cl = clip_of(c);
    const int body_pl = f.planes() ? 3 : 0;
    const Mask body = jmf_mask(f, x, base, s, scale, body_pl, cl);
    Mask rimm;
    if (f.planes() && (st.rim.a > 0 || st.shadow.a > 0)) rimm = jmf_mask(f, x, base, s, scale, 2, cl);
    if (st.shadow.a > 0) {
        Mask sil = rimm.empty() ? body : rimm;   // both planes share the glyph cells, so the two masks have the same rectangle
        if (!rimm.empty() && !body.empty() && sil.x == body.x && sil.y == body.y && sil.w == body.w && sil.h == body.h)
            for (size_t i = 0; i < sil.a.size(); i++) sil.a[i] = std::max(sil.a[i], body.a[i]);
        const Mask sh = st.shadow_blur > 0 ? blur(sil, st.shadow_blur) : sil;
        shadow(c, sh, st.shadow_dx, st.shadow_dy, st.shadow, alpha);
    }
    if (st.rim.a > 0 && !rimm.empty()) fill(c, rimm, st.rim, alpha);
    const float top = base - f.cap * scale, bot = base + 2.0f * scale;
    fill_vgrad(c, body, st.fill, top, bot, alpha);
    return f.width(s, scale);
}

struct Box { float x = 0, y = 0, w = 0, h = 0; };
inline float align_x(const Box& b, float w, Align a) { return a == RIGHT ? b.x + b.w - w : a == CENTER ? b.x + (b.w - w) / 2 : b.x; }
// One line of heavy text in a box: cut with "..." to the box width, aligned, its capitals centred in the box height. Returns the text drawn.
inline std::string heavy_box(Canvas& c, const Jmf& f, const Box& b, const std::string& s, float scale, Align al,
                             const HeavyStyle& st = HeavyStyle(), float alpha = 1.0f)
{
    if (!f.ok()) return std::string();   // no font (missing or refused menu_font.jmf): nothing drawn, the caller's flat fallback stays
    const std::string t = ellipsize(ascii(s), b.w, [&](const std::string& q) { return f.width(q, scale); });
    if (t.empty()) return t;
    const float base = b.y + (b.h + f.cap * scale) / 2;
    heavy_text(c, f, align_x(b, f.width(t, scale), al), base, t, scale, st, alpha);
    return t;
}
// One line of the game's system font in a box (cut, aligned, capitals centred), in one colour. Returns the text drawn.
inline std::string body_box(Canvas& c, const jpart::Font& f, const Box& b, const std::string& s, float scale, Align al, Rgba col, float alpha = 1.0f)
{
    if (!f.ok()) return std::string();
    const std::string t = ellipsize(ascii(s), b.w, [&](const std::string& q) { return f.width(q, scale); });
    if (t.empty()) return t;
    const float base = b.y + (b.h + f.cap * scale) / 2;
    c.text(f, align_x(b, f.width(t, scale), al), base, t, scale, col.r, col.g, col.b, alpha * col.a);
    return t;
}

}  // namespace jpui

#endif
