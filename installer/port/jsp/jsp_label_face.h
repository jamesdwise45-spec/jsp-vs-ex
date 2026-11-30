// ENHANCEMENT (lane menu-a; the owner 2026-11-29: "i dont like the font in the pause/training menu ... make the entire pause/training/ghost
// menu more aesthetic using other in game art assets", then "Style A"): the game's own heavy italic label lettering as a font.
//
// J-Stars has one real font (SpFt, upright). Every heavy italic word on its menus is a pre-rendered picture. This header cuts the letters
// out of those pictures at run time (the pictures are read from the player's disc copy by jsp_pick_art.h load_menu_a; nothing of the game
// is in the repository) and sets any ASCII text with them:
//   CHROME_OFF  white-to-grey letters, black rim (the Main Menu sub-list rows, menu2_off_tx_*): list rows and window headers
//   CHROME_ON   black letters, white glow (menu2_on_tx_*): the selected row
//   GOLD        orange-gold techno italic (the screen titles main_title_tx_*, option_title_tx_*, map_title_tx_*): screen titles
// The cutter: un-slant the picture, find the letter columns from the letters' bright (or, for CHROME_ON, dark) core, check that the count
// matches the known words and that no letter is far too thin or wide, keep each letter with its cap height and base line. A letter the game
// never painted (for example '/', '(', 'b', 'T' in the chrome face) is patched from SpFt: heavier, in the face's own fill and rim, slanted
// with the word (the art review's gap rule: never drop a whole word to SpFt for one missing letter).
// A short table of measured cuts (numbers about the art, not art) pins the sources the automatic search gets wrong; any other source is
// cut automatically and only kept when the checks pass. Header only, pure; host-tested by installer/tools/label_face_test.cpp on synthetic
// pictures.
#ifndef JSP_LABEL_FACE_H
#define JSP_LABEL_FACE_H

#include "jsp_pick_skin.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace jlface {

using jpart::Image;

enum Look { CHROME_OFF, CHROME_ON, GOLD };

// Un-slant (fwd false: italic -> upright) or slant (fwd true) a picture by `s` (tan of the lean). Output width w + pad, pad = |s| h + 2.
// Upright -> italic moves the upper rows right; bilinear along the row on premultiplied values.
inline Image shear(const Image& im, float s, bool fwd)
{
    Image o;
    if (!im.ok()) return o;
    const int pad = int(std::fabs(s) * im.h) + 2;
    o.w = im.w + pad; o.h = im.h; o.px.assign(size_t(o.w) * o.h * 4, 0);
    for (int y = 0; y < im.h; y++) {
        const float off = s * float(im.h - 1 - y);   // how far this row leans right in the italic picture
        for (int x = 0; x < o.w; x++) {
            const float sx = fwd ? float(x) - off : float(x) - float(pad) + off;
            const int ix = int(std::floor(sx)); const float f = sx - float(ix);
            float acc[4] = { 0, 0, 0, 0 };
            for (int t = 0; t < 2; t++) {
                const int xx = ix + t; const float wgt = t ? f : 1.0f - f;
                if (xx < 0 || xx >= im.w || wgt <= 0) continue;
                const uint8_t* p = &im.px[(size_t(y) * im.w + xx) * 4]; const float a = p[3] / 255.0f;
                acc[0] += p[0] * a * wgt; acc[1] += p[1] * a * wgt; acc[2] += p[2] * a * wgt; acc[3] += a * wgt;
            }
            uint8_t* q = &o.px[(size_t(y) * o.w + x) * 4];
            if (acc[3] > 0) { for (int k = 0; k < 3; k++) q[k] = uint8_t(std::clamp(acc[k] / acc[3], 0.0f, 255.0f) + 0.5f); }
            q[3] = uint8_t(std::clamp(acc[3], 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    }
    return o;
}
// the letters' core: the bright body (chrome white / gold) or, for the selected look, the black body inside its glow
inline bool core_px(const uint8_t* p, Look look, int th)
{
    if (look == CHROME_ON) return p[3] > 200 && (p[0] + p[1] + p[2]) < 70 * 3;
    if (look == GOLD) return p[3] > 160 && p[0] > th && p[1] > 60;
    return p[3] > 160 && (p[0] + p[1] + p[2]) > th * 3;
}

struct Glyph { Image img; float cap = 0, base = 0, l = 0, w = 0; bool patched = false; };
struct Cut { float slant = 0; int th = 0; std::vector<std::pair<int, int>> runs; };   // runs: [x0, x1) of each letter in the upright picture

inline bool narrow_ok(char c) { return std::string("iljtfrI1-.!'").find(c) != std::string::npos; }
inline bool wide_ok(char c) { return std::string("mwMW").find(c) != std::string::npos; }
inline std::string letters(const std::string& t) { std::string s; for (char c : t) if (c != ' ') s += c; return s; }

// the letter runs of an upright picture at one threshold; empty when the count or the widths do not fit the text
inline std::vector<std::pair<int, int>> runs_of(const Image& up, Look look, int th, const std::string& text)
{
    const std::string ch = letters(text);
    std::vector<std::pair<int, int>> r;
    int start = -1;
    for (int x = 0; x <= up.w; x++) {
        bool any = false;
        if (x < up.w) for (int y = 0; y < up.h && !any; y++) any = core_px(&up.px[(size_t(y) * up.w + x) * 4], look, th);
        if (any && start < 0) start = x;
        if (!any && start >= 0) { r.push_back({ start, x }); start = -1; }
    }
    if (r.size() != ch.size() || r.empty()) return {};
    std::vector<int> ws; for (auto& q : r) ws.push_back(q.second - q.first);
    std::vector<int> sw = ws; std::nth_element(sw.begin(), sw.begin() + sw.size() / 2, sw.end());
    const float mw = float(sw[sw.size() / 2]);
    for (size_t i = 0; i < ws.size(); i++)
        if ((ws[i] < 0.6f * mw && !narrow_ok(ch[i])) || (ws[i] > 1.9f * mw && !wide_ok(ch[i]))) return {};
    return r;
}
// The automatic search: the slant and threshold whose cut has the widest smallest gap (letters cleanly apart).
inline bool auto_cut(const Image& im, Look look, const std::string& text, Cut& out)
{
    const float lo = look == GOLD ? 0.26f : 0.30f, hi = look == GOLD ? 0.50f : 0.40f;
    static const int ths_chrome[6] = { 190, 150, 120, 220, 220, 220 }, ths_gold[6] = { 170, 200, 140, 120, 100, 185 };
    const int* ths = look == GOLD ? ths_gold : ths_chrome;
    // 1. the slant: upright letters fill the fewest columns (counted at a middle threshold, whatever the run count)
    const int ref = look == GOLD ? 140 : 150;
    struct S { float s; int cols; Image up; };
    std::vector<S> ss;
    for (int k = 0; lo + 0.02f * k <= hi + 1e-4f; k++) {
        S q; q.s = lo + 0.02f * k; q.up = shear(im, q.s, false); q.cols = 0;
        for (int x = 0; x < q.up.w; x++) { bool any = false; for (int y = 0; y < q.up.h && !any; y++) any = core_px(&q.up.px[(size_t(y) * q.up.w + x) * 4], look, ref); q.cols += any; }
        ss.push_back(std::move(q));
    }
    std::stable_sort(ss.begin(), ss.end(), [](const S& a, const S& b) { return a.cols < b.cols; });
    // 2. at the best slant that cuts at all: the threshold whose cut has the widest smallest gap (letters cleanly apart)
    for (const S& q : ss) {
        float best = -1e9f; bool found = false;
        for (int t = 0; t < (look == CHROME_ON ? 1 : look == GOLD ? 6 : 4); t++) {
            std::vector<std::pair<int, int>> r = runs_of(q.up, look, ths[t], text);
            if (r.empty()) continue;
            int mg = 9; float sum = 0;
            for (size_t i = 0; i + 1 < r.size(); i++) { const int g = r[i + 1].first - r[i].second; mg = i ? std::min(mg, g) : g; sum += float(g); }
            const float score = float(mg) + 0.01f * sum;
            if (!found || score > best) { found = true; best = score; out.slant = q.s; out.th = ths[t]; out.runs = r; }
        }
        if (found) return true;
    }
    return false;
}

// A measured cut for a source the automatic search gets wrong (desk: label_face_test --data ... --cuts). Numbers only.
struct PinnedCut { const char* name; float slant; int th; };
inline const std::vector<PinnedCut>& pinned()
{
    static const std::vector<PinnedCut> v = {};   // filled from the desk run when a source needs it (see MENU_A_RESULTS.md)
    return v;
}

struct Face {
    Look look = CHROME_OFF;
    float slant = 0.3f, track = 0.08f, space = 0.45f, cap = 0;   // track / space: in caps
    std::map<char, Glyph> g;
    int sources = 0, tried = 0;
    std::vector<std::string> log;
    bool ok() const { return sources > 0; }
    bool has(char c) const { const auto it = g.find(c); return it != g.end() && !it->second.patched; }
    // the letters of `s` this face only has as patches
    std::string patched_in(const std::string& s) const
    {
        std::string o;
        for (char c : s) { if (c == ' ') continue; const auto it = g.find(c); if ((it == g.end() || it->second.patched) && o.find(c) == std::string::npos) o += c; }
        return o;
    }
};

inline float median(std::vector<float> v) { if (v.empty()) return 0; std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end()); return v[v.size() / 2]; }

// Adds the letters of one source picture (first source wins a letter). false: the source was not cut cleanly (nothing kept).
inline bool add_source(Face& f, const std::string& name, const Image& im, const std::string& text, std::vector<float>& slants,
                       std::vector<float>& tracks, std::vector<float>& spaces, std::vector<float>& caps)
{
    f.tried++;
    Cut c; bool got = false;
    for (const PinnedCut& p : pinned()) if (name == p.name) {
        c.slant = p.slant; c.th = p.th; c.runs = runs_of(shear(im, p.slant, false), f.look, p.th, text); got = !c.runs.empty();
        if (!got) f.log.push_back(name + ": the pinned cut no longer fits");
    }
    if (!got) got = auto_cut(im, f.look, text, c);
    if (!got) { f.log.push_back(name + ": not cut"); return false; }
    const Image up = shear(im, c.slant, false);
    const std::string ch = letters(text);
    const std::vector<std::pair<int, int>>& r = c.runs;
    // cap and base line from the capitals and digits (J and Q reach below), else from the tall lower-case letters; measured on the whole
    // body (a fixed low threshold: the cut's own threshold can miss the darker foot of the chrome letters and make the cap too small)
    const int mth = f.look == GOLD ? 110 : 100;
    std::vector<float> tops, bots;
    for (size_t i = 0; i < ch.size(); i++) {
        const char q = ch[i];
        const bool upper = ((q >= 'A' && q <= 'Z') || (q >= '0' && q <= '9')) && q != 'J' && q != 'Q';
        if (!upper) continue;
        int t = -1, b = -1;
        for (int y = 0; y < up.h; y++) for (int x = r[i].first; x < r[i].second; x++)
            if (core_px(&up.px[(size_t(y) * up.w + x) * 4], f.look, mth)) { if (t < 0) t = y; b = y; }
        if (t >= 0) { tops.push_back(float(t)); bots.push_back(float(b)); }
    }
    if (tops.empty()) {   // no capital: x-height letters would give a wrong cap; take the whole core's extent of the tallest letters
        for (size_t i = 0; i < ch.size(); i++) {
            int t = -1, b = -1;
            for (int y = 0; y < up.h; y++) for (int x = r[i].first; x < r[i].second; x++)
                if (core_px(&up.px[(size_t(y) * up.w + x) * 4], f.look, mth)) { if (t < 0) t = y; b = y; }
            if (t >= 0 && std::string("bdfhklt").find(ch[i]) != std::string::npos) { tops.push_back(float(t)); bots.push_back(float(b)); }
        }
    }
    if (tops.empty()) { f.log.push_back(name + ": no cap height"); return false; }
    const float base = median(bots), cap = base - median(tops) + 1;
    if (cap < 6) { f.log.push_back(name + ": cap too small"); return false; }
    std::vector<int> bounds; bounds.push_back(std::max(0, r[0].first - 6));
    for (size_t i = 0; i + 1 < r.size(); i++) bounds.push_back((r[i].second + r[i + 1].first) / 2);
    bounds.push_back(std::min(up.w, r.back().second + 6));
    for (size_t i = 0; i < ch.size(); i++) {
        if (f.g.count(ch[i]) && !f.g[ch[i]].patched) continue;
        Glyph gl; gl.cap = cap; gl.base = base; gl.l = float(r[i].first - bounds[i]); gl.w = float(r[i].second - r[i].first);
        gl.img.w = bounds[i + 1] - bounds[i]; gl.img.h = up.h; gl.img.px.resize(size_t(gl.img.w) * gl.img.h * 4);
        for (int y = 0; y < up.h; y++) std::copy_n(&up.px[(size_t(y) * up.w + bounds[i]) * 4], size_t(gl.img.w) * 4, &gl.img.px[size_t(y) * gl.img.w * 4]);
        f.g[ch[i]] = std::move(gl);
    }
    for (size_t i = 0; i + 1 < r.size(); i++) tracks.push_back(float(r[i + 1].first - r[i].second) / cap);
    size_t k = 0;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] == ' ') { if (k > 0 && k < r.size()) spaces.push_back(float(r[k].first - r[k - 1].second) / cap); continue; }
        k++;
    }
    slants.push_back(c.slant); caps.push_back(cap);
    f.sources++;
    return true;
}

// ---- patched letters (SpFt made heavy, in the face's look) ----------------------------------------------------------------------------
inline std::vector<float> dilate(const std::vector<float>& s, int W, int H, float r)
{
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
}
inline Glyph patch(const jpart::Font& font, char ch, Look look, float cap)
{
    Glyph gl; gl.patched = true;
    if (!font.ok() || font.cap <= 0 || cap < 4) return gl;
    const float sc = cap / float(font.cap);
    const std::string s(1, ch);
    const float weight = std::max(1.0f, cap * 0.10f), rim = std::max(1.5f, cap * 0.10f), m = weight + rim + 3;
    const int W = int(std::ceil(font.width(s, sc) + 2 * m)), H = int(std::ceil(cap * 2.0f));
    const float base = std::round(cap * 1.45f);
    jpskin::Canvas c; c.make(W, H);
    c.text(font, m, base, s, sc, 255, 255, 255, 1.0f);
    std::vector<float> cov(size_t(W) * H);
    for (size_t i = 0; i < cov.size(); i++) cov[i] = std::min(1.0f, c.c[i * 4 + 3]);
    const std::vector<float> body = dilate(cov, W, H, weight), out = dilate(body, W, H, rim);
    gl.img.w = W; gl.img.h = H; gl.img.px.assign(size_t(W) * H * 4, 0);
    int x0 = W, x1 = -1;
    const float top = base - cap;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const size_t i = size_t(y) * W + x; const float b = body[i], r = out[i];
        const float g = std::clamp((y - top) / cap, 0.0f, 1.0f);
        float R = 0, G = 0, B = 0, a = 0;
        if (look == CHROME_ON) { const float gl_ = r * 0.85f; a = std::max(b, gl_); const float l = a > 0 ? 255.0f * (gl_ * (1 - b)) / a : 0; R = G = B = l; }
        else if (look == GOLD) {
            a = std::max(b, r); const float k = a > 0 ? b / a : 0;
            R = (240 + (230 - 240) * g) * k + 90 * (1 - k); G = (210 + (120 - 210) * g) * k + 36 * (1 - k); B = (60 + (8 - 60) * g) * k + 8 * (1 - k);
        } else { a = std::max(b, r); const float l = (251.0f + (189.0f - 251.0f) * g) * (a > 0 ? b / a : 0); R = G = B = l; }
        if (b > 0.5f) { x0 = std::min(x0, x); x1 = std::max(x1, x); }
        if (a <= 0) continue;
        uint8_t* o = &gl.img.px[i * 4];
        o[0] = uint8_t(std::clamp(R, 0.0f, 255.0f)); o[1] = uint8_t(std::clamp(G, 0.0f, 255.0f)); o[2] = uint8_t(std::clamp(B, 0.0f, 255.0f));
        o[3] = uint8_t(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f);
    }
    gl.cap = cap; gl.base = base;
    if (x1 < x0) { gl.l = m; gl.w = font.width(s, sc); } else { gl.l = float(x0); gl.w = float(x1 - x0 + 1); }
    return gl;
}

// Builds a face from its source pictures (name, text); `font` patches the printable ASCII letters the sources do not have.
inline Face build(Look look, const std::vector<jpart::LabelSrc>& src, const jpart::Font* font)
{
    Face f; f.look = look;
    std::vector<float> slants, tracks, spaces, caps;
    for (const jpart::LabelSrc& s : src) add_source(f, s.name, s.img, s.text, slants, tracks, spaces, caps);
    if (!slants.empty()) f.slant = median(slants);
    if (!tracks.empty()) f.track = std::clamp(median(tracks), 0.0f, 0.3f);
    if (!spaces.empty()) f.space = std::clamp(median(spaces), 0.32f, 0.8f);
    f.cap = caps.empty() ? 28.0f : median(caps);
    if (font && font->ok() && f.ok())
        for (int c = 33; c < 127; c++) if (!f.g.count(char(c)) && font->g[c - 32].ok) {
            Glyph p = patch(*font, char(c), look, f.cap);
            if (p.img.ok() && p.cap > 0) f.g[char(c)] = std::move(p);   // review M3: never a zero-cap glyph (render divides by it)
        }
    return f;
}

// A set line: the picture (slanted), its base line row and the x of the first letter's foot at the base line (place the picture at
// (x - left, base_y - base)).
struct Label { Image img; float base = 0, left = 0, width = 0; bool ok() const { return img.ok(); } };
inline float advance(const Face& f, const std::string& s, float cap)
{
    float x = 0; bool first = true;
    for (char c : s) {
        if (c == ' ') { x += f.space * cap; continue; }
        const auto it = f.g.find(c); if (it == f.g.end() || it->second.cap <= 0) continue;
        if (!first) x += f.track * cap;
        x += it->second.w * cap / it->second.cap; first = false;
    }
    return x;
}
// `s` at capital height `cap` (layout pixels). Empty when the face is not there (the caller writes SpFt instead: never a blank row).
inline Label render(const Face& f, const std::string& s, float cap)
{
    Label L;
    if (!f.ok() || s.empty() || cap < 2) return L;
    const float m = cap * 0.6f, w = advance(f, s, cap);
    const int H = int(std::ceil(cap * 2.0f)), W = int(std::ceil(w + 2 * m));
    const float base = std::round(cap * 1.45f);
    jpskin::Canvas c; c.make(W, H);
    float x = m; bool first = true;
    for (char ch : s) {
        if (ch == ' ') { x += f.space * cap; continue; }
        const auto it = f.g.find(ch); if (it == f.g.end() || it->second.cap <= 0 || !it->second.img.ok()) continue;
        const Glyph& g = it->second; const float k = cap / g.cap;
        if (!first) x += f.track * cap;
        c.image(g.img, x - g.l * k, base - g.base * k, g.img.w * k, g.img.h * k, 1.0f);
        x += g.w * k; first = false;
    }
    Image up; up.w = c.w; up.h = c.h; c.straight(up.px);
    L.img = shear(up, f.slant, true);
    L.base = base; L.left = m + f.slant * float(H - 1 - base); L.width = w;
    return L;
}
// render() fitted into `maxw` (the cap shrinks, never below 70 %)
inline Label render_fit(const Face& f, const std::string& s, float cap, float maxw)
{
    const float w = advance(f, s, cap);
    if (w > maxw && w > 0) cap = std::max(cap * 0.7f, cap * maxw / w);
    return render(f, s, cap);
}

struct Faces {
    Face off, on, gold;
    std::string summary() const
    {
        auto one = [](const char* n, const Face& f) {
            std::string have; for (const auto& kv : f.g) if (!kv.second.patched) have += kv.first;
            return std::string(n) + " " + std::to_string(f.sources) + "/" + std::to_string(f.tried) + " sources (" + have + ")";
        };
        return one("chrome", off) + ", " + one("chrome on", on) + ", " + one("gold", gold);
    }
};
inline Faces build_all(const jpart::MenuA& m, const jpart::Font* font)
{
    Faces F;
    F.off = build(CHROME_OFF, m.chrome_off, font); F.on = build(CHROME_ON, m.chrome_on, font); F.gold = build(GOLD, m.gold, font);
    return F;
}

}  // namespace jlface

#endif
