// jsp_ghost_profile.h -- ENHANCEMENT (opt-in, off until used): ghost creative control, the player's edits to a ghost (lane 3 of
// GHOST_CREATIVE_CONTROL_DESIGN.md, section L). Pure: text in, text out, no game or file calls, so installer/tools/ghost_profile_test.cpp runs
// it on the host. The glue (feat_ghost_training.cpp) reads and writes the files (.tmp, then rename) and hands compile()'s Tune to the Policy.
//
// The tune file: <ghosts folder>\tune\<profile_id>.jgtune (design 11.1). The .jghost never changes when the player edits (its body SHA,
// "Verified" and the signed index keep working); the edits only reweight the ghost's own choices at run time (jsp_ghost_tune.h, lane 2).
//   ASCII text, one key=value per line, CRLF on save (LF read too). First line "# jgtune <version>" (1 today). Unknown keys, comments and
//   other lines are kept in their order and written back after the known keys (a newer build's keys survive an older build's save).
//   A known key with a bad value is dropped, with a log line; the last of two equal keys wins.
//   Keys (lower case):
//     preset=like_me|my_best|more_aggressive|defensive|combo_heavy|zoner|wild|custom   the label the Workshop shows
//     style.aggr style.def style.cmb_cont style.cmb_len style.var style.risk style.range = -3..3   the slider steps (they are what plays)
//     best.<same names> = -3..3       the "My best" steps from the player's data when they were last computed (lane 1 advise my_best_steps)
//     fam.<8 hex>=never|less|fav15|fav2|fav3, open.<8 hex>=15|2, pun.<8 hex>=15|2   per move family (jgh::family_id)
//     lvl.<1-4>.preset=<preset>|same, lvl.<n>.react=-3..6, lvl.<n>.learn=off|07|05|035, lvl.<n>.temp=80..400 (x100)
//     name=<alias, jgh::alias_ok>, icon=<char 0-999>:<costume 0-99>
//     sugg.rejected=<id,id,...>       advice ids the player turned down (sugg.applied is read as the same key, the design's first name)
//
// FIRST VERSION (owner ruling 13.S): the Simple Workshop uses preset, the three Simple sliders (Aggression, Defence, Combos = cmb_cont and
// cmb_len together), best.* and sugg.rejected. The other keys parse, save and compile already, so a NEXT-VERSION file loads unchanged;
// their rows (Advanced style, moves, levels, name and icon) stay hidden until then. Coming next in this lane: the .jgsel training-data
// selection (parse_sel / save_sel), jsp_ghost_reclist.h scan_headers, and the C++ builder (jsp_ghost_build.cpp, parity with ghost_build.py).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>
#include "jsp_ghost_core.h"
#include "jsp_ghost_tune.h"   // lane 2: jgh::Tune, FamilyRule, LevelOverride, kSliders, tune_clamp

namespace jgp {

inline constexpr int kTuneVersion = 1;
inline constexpr size_t kMaxFam = 1024;        // move families with a rule (a ghost has at most 1024 actions)
inline constexpr size_t kMaxRejected = 256;
inline constexpr size_t kMaxOther = 512;       // unknown lines kept (a hand-edited file cannot grow without end)
inline constexpr double kStepMul = 1.4;        // design 3: one slider step = x1.4 (+3 about x2.7, -3 about x0.36)

// slider ids in file order (jgh::Slider order)
inline const char* const kSliderKey[jgh::kSliders] = { "aggr", "def", "cmb_cont", "cmb_len", "var", "risk", "range" };

struct Profile {
    int version = 1;
    std::string preset = "like_me";
    int8_t step[jgh::kSliders] = {};
    std::vector<jgh::FamilyRule> fam;          // sorted by family, no all-default rule
    jgh::LevelOverride lvl[4];
    std::string lvl_preset[4];                 // "" = same as the style
    std::string name;
    int icon_char = -1, icon_costume = 0;
    std::vector<uint32_t> rejected;
    std::vector<std::string> other;
    // additive (L.5, lane 3): the data-driven "My best" steps last computed, so a level preset "my_best" compiles without the stats file
    int8_t best[jgh::kSliders] = {};
    bool best_ok = false;
};

// ---- presets (design 3: fixed slider sets; "My best" from the player's data, Variety 0) ----
// Range: a step > 0 = Rushdown, < 0 = Zoner (L.5, confirmed by lane 2). Combos in the presets moves continuation and length together.
struct PresetDef { const char* id; const char* label; bool advanced; int8_t s[jgh::kSliders]; };
inline const PresetDef kPresets[] = {
    { "like_me",         "Like me",         false, {  0,  0,  0,  0,  0,  0,  0 } },
    { "my_best",         "My best",         false, {  0,  0,  0,  0,  0,  0,  0 } },   // steps come from the data
    { "more_aggressive", "More aggressive", false, {  2, -1,  1,  1,  0,  1,  1 } },
    { "defensive",       "Defensive",       false, { -1,  2,  0,  0,  0, -1,  0 } },
    { "combo_heavy",     "Combo heavy",     false, {  1,  0,  3,  3,  0,  0,  0 } },
    { "zoner",           "Zoner",           true,  { -1,  1,  0,  0,  0, -1, -2 } },
    { "wild",            "Wild",            true,  {  0,  0,  0,  0,  3,  1,  0 } },
};
inline constexpr int kPresetCount = (int)(sizeof kPresets / sizeof kPresets[0]);
inline const PresetDef* find_preset(const std::string& id)
{
    for (const PresetDef& p : kPresets) if (id == p.id) return &p;
    return nullptr;
}
inline bool preset_ok(const std::string& id) { return id == "custom" || find_preset(id) != nullptr; }

inline int8_t clamp_step(int v) { return (int8_t)(v < -3 ? -3 : v > 3 ? 3 : v); }

// The steps of a preset. my_best: the player's data-driven steps (nullptr = all 0) with Variety forced to 0. An unknown preset or "custom"
// gives all 0 (the caller keeps its own steps for "custom").
inline void preset_steps(const std::string& preset, const int8_t my_best[jgh::kSliders], int8_t out[jgh::kSliders])
{
    for (int i = 0; i < jgh::kSliders; i++) out[i] = 0;
    if (preset == "my_best") {
        if (my_best) for (int i = 0; i < jgh::kSliders; i++) out[i] = clamp_step(my_best[i]);
        out[jgh::kVar] = 0;
        return;
    }
    if (const PresetDef* p = find_preset(preset)) for (int i = 0; i < jgh::kSliders; i++) out[i] = p->s[i];
}

// Pick a preset in the Workshop: the label and its steps (a later slider move makes the label "custom"; the steps are what plays)
inline void apply_preset(Profile* p, const std::string& preset, const int8_t my_best[jgh::kSliders])
{
    if (!preset_ok(preset) || preset == "custom") return;
    p->preset = preset;
    preset_steps(preset, my_best ? my_best : (p->best_ok ? p->best : nullptr), p->step);
}
// The Simple "Combos" slider: continuation and length together
inline void set_simple_combos(Profile* p, int step) { p->step[jgh::kCmbCont] = p->step[jgh::kCmbLen] = clamp_step(step); p->preset = "custom"; }
// Whether the steps still equal the labelled preset (the Workshop shows "custom" otherwise)
inline bool steps_match_preset(const Profile& p)
{
    if (p.preset == "custom") return false;
    int8_t s[jgh::kSliders];
    preset_steps(p.preset, p.best_ok ? p.best : nullptr, s);
    return std::memcmp(s, p.step, sizeof s) == 0;
}

// ---- the profile id (design 11.1): the idnt ghost id (32 hex), else the first 16 bytes of the body SHA-256 in hex ----
inline std::string hex_of(const uint8_t* b, size_t n)
{
    static const char* k = "0123456789abcdef";
    std::string s;
    for (size_t i = 0; i < n; i++) { s += k[b[i] >> 4]; s += k[b[i] & 15]; }
    return s;
}
// The ghost id of a file's idnt section (format 2), false when there is none or it is all zero. Reads only the section table; the caller
// has loaded the file with jgh::load first (bounds are still checked here).
inline bool idnt_ghost_id(const uint8_t* d, size_t n, uint8_t out[16])
{
    if (!d || n < (size_t)jgh::kHeader + 4 || std::memcmp(d, "JGHOST\r\n", 8)) return false;
    const uint8_t* b = d + jgh::kHeader; const size_t body = n - jgh::kHeader;
    const uint32_t cnt = jgh::rd16(b);
    if (cnt > jgh::kMaxSections || 4 + 12ull * cnt > body) return false;
    for (uint32_t i = 0; i < cnt; i++) {
        const uint8_t* e = b + 4 + 12 * i;
        const uint32_t t = jgh::rd32(e), off = jgh::rd32(e + 4), sz = jgh::rd32(e + 8);
        if (t != jgh::tag("idnt") || sz < 20 || (uint64_t)off + sz > body) continue;
        bool any = false;
        for (int j = 0; j < 16; j++) { out[j] = b[off + 4 + j]; any |= out[j] != 0; }
        return any;
    }
    return false;
}
// From the loaded ghost: jgh::Ghost keeps no idnt bytes (the loader skips the section), so this is the body-SHA id. A format 2 ghost's
// stable id needs the file bytes: profile_id(bytes, n) below (L.5, lane 3).
inline std::string profile_id(const jgh::Ghost& g) { return hex_of(g.sha, 16); }
// From the file bytes: the idnt ghost id when present, else the first 16 bytes of the header's body SHA-256. "" for a file too short.
inline std::string profile_id(const uint8_t* d, size_t n)
{
    uint8_t gid[16];
    if (idnt_ghost_id(d, n, gid)) return hex_of(gid, 16);
    if (!d || n < (size_t)jgh::kHeader) return "";
    return hex_of(d + 84, 16);
}

// ---- parse / save ----
namespace detail {
inline bool int_of(const std::string& s, int lo, int hi, int* v)
{
    if (s.empty() || s.size() > 6) return false;
    size_t i = 0; bool neg = false;
    if (s[0] == '-' || s[0] == '+') { neg = s[0] == '-'; i = 1; }
    if (i >= s.size()) return false;
    int n = 0;
    for (; i < s.size(); i++) { if (s[i] < '0' || s[i] > '9') return false; n = n * 10 + (s[i] - '0'); }
    if (neg) n = -n;
    if (n < lo || n > hi) return false;
    *v = n; return true;
}
inline bool hex32(const std::string& s, uint32_t* v)
{
    if (s.size() != 8) return false;
    uint32_t n = 0;
    for (char c : s) {
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return false;
        n = n << 4 | (uint32_t)d;
    }
    if (!n) return false;   // family 0 is never a family
    *v = n; return true;
}
inline std::string hex8(uint32_t v) { char b[12]; std::snprintf(b, sizeof b, "%08x", v); return b; }
inline jgh::FamilyRule* rule_of(std::vector<jgh::FamilyRule>* v, uint32_t fam)
{
    size_t lo = 0, hi = v->size();
    while (lo < hi) { const size_t m = (lo + hi) / 2; if ((*v)[m].family < fam) lo = m + 1; else hi = m; }
    if (lo < v->size() && (*v)[lo].family == fam) return &(*v)[lo];
    if (v->size() >= kMaxFam) return nullptr;
    jgh::FamilyRule r; r.family = fam;
    return &*v->insert(v->begin() + (long)lo, r);
}
inline bool rule_default(const jgh::FamilyRule& r) { return r.use == jgh::kUseNormal && r.opener == 100 && r.punish == 100; }
inline const char* const kUseWord[] = { "normal", "less", "fav15", "fav2", "fav3", "never" };
inline const char* mult_word(uint8_t x) { return x == 150 ? "15" : x == 200 ? "2" : nullptr; }
inline const char* learn_word(uint8_t p) { return p == 0 ? "off" : p == 70 ? "07" : p == 50 ? "05" : p == 35 ? "035" : nullptr; }
}  // namespace detail

inline bool level_default(const jgh::LevelOverride& l) { return l.react == 0 && l.punish == 0xFF && l.temp_x100 == 0; }

// Parse a .jgtune text. false only when the first line is not "# jgtune <n>" (then *p is a fresh Profile). log (optional): one line per
// dropped value.
inline bool parse(const std::string& text, Profile* p, std::vector<std::string>* log)
{
    using namespace detail;
    *p = Profile();
    auto say = [&](const std::string& l) { if (log) log->push_back(l); };
    size_t a = 0; bool first = true;
    while (a <= text.size()) {
        size_t e = text.find('\n', a); if (e == std::string::npos) e = text.size();
        std::string l = text.substr(a, e - a); a = e + 1;
        if (!l.empty() && l.back() == '\r') l.pop_back();
        if (first) {
            first = false;
            int v = 0;
            if (l.rfind("# jgtune ", 0) != 0 || !int_of(l.substr(9), 1, 9999, &v)) { *p = Profile(); return false; }
            p->version = v;
            if (e == text.size()) break;
            continue;
        }
        if (l.empty()) { if (e == text.size()) break; continue; }
        const size_t eq = l.find('=');
        const std::string k = eq == std::string::npos ? "" : l.substr(0, eq), v = eq == std::string::npos ? "" : l.substr(eq + 1);
        bool known = true, ok = true;
        int n = 0; uint32_t fam = 0;
        if (l[0] == '#' || k.empty()) known = false;
        else if (k == "preset") { if (preset_ok(v)) p->preset = v; else ok = false; }
        else if (k.rfind("style.", 0) == 0 || k.rfind("best.", 0) == 0) {
            const bool best = k[0] == 'b'; const std::string s = k.substr(best ? 5 : 6);
            int idx = -1; for (int i = 0; i < jgh::kSliders; i++) if (s == kSliderKey[i]) idx = i;
            if (idx < 0) known = false;
            else if (!int_of(v, -3, 3, &n)) ok = false;
            else if (best) { p->best[idx] = (int8_t)n; p->best_ok = true; }
            else p->step[idx] = (int8_t)n;
        }
        else if (k.rfind("fam.", 0) == 0 || k.rfind("open.", 0) == 0 || k.rfind("pun.", 0) == 0) {
            const size_t dot = k.find('.');
            const std::string kind = k.substr(0, dot);
            if (!hex32(k.substr(dot + 1), &fam)) ok = false;
            else if (kind == "fam") {
                int u = -1; for (int i = 0; i < 6; i++) if (v == kUseWord[i]) u = i;
                jgh::FamilyRule* r = u >= 0 ? rule_of(&p->fam, fam) : nullptr;
                if (r) r->use = (uint8_t)u; else ok = false;
            } else {
                const uint8_t m = v == "15" ? 150 : v == "2" ? 200 : v == "off" || v == "1" ? 100 : 0;
                jgh::FamilyRule* r = m ? rule_of(&p->fam, fam) : nullptr;
                if (!r) ok = false;
                else if (kind == "open") r->opener = m; else r->punish = m;
            }
        }
        else if (k.rfind("lvl.", 0) == 0 && k.size() > 6 && k[4] >= '1' && k[4] <= '4' && k[5] == '.') {
            const int li = k[4] - '1'; const std::string f = k.substr(6);
            jgh::LevelOverride& L = p->lvl[li];
            if (f == "preset") { if (v == "same") p->lvl_preset[li].clear(); else if (preset_ok(v) && v != "custom") p->lvl_preset[li] = v; else ok = false; }
            else if (f == "react") { if (int_of(v, -3, 6, &n)) L.react = (int8_t)n; else ok = false; }
            else if (f == "learn") { const uint8_t q = v == "off" ? 0 : v == "07" ? 70 : v == "05" ? 50 : v == "035" ? 35 : 0xFE; if (q != 0xFE) L.punish = q; else ok = false; }
            else if (f == "temp") { if (int_of(v, 80, 400, &n)) L.temp_x100 = (uint16_t)n; else ok = false; }
            else known = false;
        }
        else if (k == "name") { if (jgh::alias_ok(v)) p->name = v; else ok = false; }
        else if (k == "icon") {
            const size_t c = v.find(':'); int ch = 0, co = 0;
            if (c != std::string::npos && int_of(v.substr(0, c), 0, 999, &ch) && int_of(v.substr(c + 1), 0, 99, &co)) { p->icon_char = ch; p->icon_costume = co; }
            else ok = false;
        }
        else if (k == "sugg.rejected" || k == "sugg.applied") {
            std::vector<uint32_t> ids; size_t q = 0;
            while (ok && q <= v.size() && !v.empty()) {
                size_t c = v.find(',', q); if (c == std::string::npos) c = v.size();
                if (!int_of(v.substr(q, c - q), 0, 999999, &n)) ok = false; else ids.push_back((uint32_t)n);
                q = c + 1;
            }
            if (ok) { for (uint32_t id : ids) { bool dup = false; for (uint32_t x : p->rejected) dup |= x == id; if (!dup && p->rejected.size() < kMaxRejected) p->rejected.push_back(id); } }
        }
        else known = false;
        if (!known) { if (p->other.size() < kMaxOther) p->other.push_back(l); }
        else if (!ok) say("jgtune: dropped " + l.substr(0, 80) + " (bad value)");
        if (e == text.size()) break;
    }
    // a rule that ended up all default (fam.x=normal, open.x=off) is no rule
    for (size_t i = 0; i < p->fam.size();) { if (detail::rule_default(p->fam[i])) p->fam.erase(p->fam.begin() + (long)i); else i++; }
    return true;
}
inline bool parse(const std::string& text, Profile* p) { return parse(text, p, nullptr); }

// The file text (CRLF). Deterministic: known keys in a fixed order, then the kept unknown lines.
inline std::string save(const Profile& p)
{
    using namespace detail;
    std::string t = "# jgtune " + std::to_string(kTuneVersion) + "\r\n";
    auto kv = [&](const std::string& k, const std::string& v) { t += k + "=" + v + "\r\n"; };
    kv("preset", preset_ok(p.preset) ? p.preset : "custom");
    for (int i = 0; i < jgh::kSliders; i++) kv(std::string("style.") + kSliderKey[i], std::to_string((int)clamp_step(p.step[i])));
    if (p.best_ok) for (int i = 0; i < jgh::kSliders; i++) kv(std::string("best.") + kSliderKey[i], std::to_string((int)clamp_step(p.best[i])));
    for (const jgh::FamilyRule& r : p.fam) {
        if (!r.family || rule_default(r)) continue;
        if (r.use != jgh::kUseNormal && r.use <= jgh::kUseNever) kv("fam." + hex8(r.family), kUseWord[r.use]);
        if (const char* w = mult_word(r.opener)) kv("open." + hex8(r.family), w);
        if (const char* w = mult_word(r.punish)) kv("pun." + hex8(r.family), w);
    }
    for (int i = 0; i < 4; i++) {
        const std::string b = "lvl." + std::to_string(i + 1) + ".";
        if (!p.lvl_preset[i].empty() && preset_ok(p.lvl_preset[i]) && p.lvl_preset[i] != "custom") kv(b + "preset", p.lvl_preset[i]);
        const jgh::LevelOverride& L = p.lvl[i];
        if (L.react && L.react >= -3 && L.react <= 6) kv(b + "react", std::to_string((int)L.react));
        if (const char* w = L.punish != 0xFF ? learn_word(L.punish) : nullptr) kv(b + "learn", w);
        if (L.temp_x100 >= 80 && L.temp_x100 <= 400) kv(b + "temp", std::to_string((int)L.temp_x100));
    }
    if (jgh::alias_ok(p.name)) kv("name", p.name);
    if (p.icon_char >= 0 && p.icon_char <= 999 && p.icon_costume >= 0 && p.icon_costume <= 99) kv("icon", std::to_string(p.icon_char) + ":" + std::to_string(p.icon_costume));
    if (!p.rejected.empty()) {
        std::string v;
        for (size_t i = 0; i < p.rejected.size() && i < kMaxRejected; i++) { if (i) v += ','; v += std::to_string(p.rejected[i]); }
        kv("sugg.rejected", v);
    }
    for (const std::string& l : p.other) if (l.rfind("# jgtune ", 0) != 0) t += l + "\r\n";
    return t;
}

// ---- compile: presets + steps + level -> the runtime Tune (design 3; lane 2's tune_weight applies it) ----
inline float step_mul(int s) { return (float)std::pow(kStepMul, s); }

// The steps that play at a level (1-4): the level's own preset when it has one, else the style's steps
inline void level_steps(const Profile& p, int level, int8_t out[jgh::kSliders])
{
    const int li = level >= 1 && level <= 4 ? level - 1 : -1;
    if (li >= 0 && !p.lvl_preset[li].empty() && find_preset(p.lvl_preset[li])) preset_steps(p.lvl_preset[li], p.best_ok ? p.best : nullptr, out);
    else for (int i = 0; i < jgh::kSliders; i++) out[i] = clamp_step(p.step[i]);
}

// Classes (jgh::Cls) and the direction buckets of dir_band: 0 toward, 1 side, 2 away. Bands: 0 close, 1 mid, 2 far (jgh::d3).
inline jgh::Tune compile(const Profile& p, int level)
{
    using namespace jgh;
    Tune t;
    for (auto& r : t.cls_band) for (float& v : r) v = 1.0f;
    for (auto& r : t.dir_band) for (float& v : r) v = 1.0f;
    int8_t s[kSliders];
    level_steps(p, level, s);
    for (int i = 0; i < kSliders; i++) t.step[i] = s[i];
    static const int kAttack[] = { kLight, kHeavy, kSpecial, kAir };
    // Aggression: attack classes x m, Neutral x 1/m; toward x sqrt(m), away x 1/m
    if (s[kAggr]) {
        const float m = step_mul(s[kAggr]);
        for (int b = 0; b < 3; b++) {
            for (int c : kAttack) t.cls_band[b][c] *= m;
            t.cls_band[b][kNeutral] /= m;
            t.dir_band[b][0] *= std::sqrt(m);
            t.dir_band[b][2] /= m;
        }
    }
    // Defence: guard x m only while the opponent attacks (lane 2 applies the context)
    t.guard_when_attacked = step_mul(s[kDef]);
    // Combo continuation: ngram beta 2 + 0.66 per step (0..4); at +2 and over the hit window grows from 12 to 18 ticks
    t.ngram_beta = (float)(kNgramBeta + 0.66 * s[kCmbCont]);
    if (t.ngram_beta < 0) t.ngram_beta = 0;
    if (t.ngram_beta > 4) t.ngram_beta = 4;
    t.ngram_window = s[kCmbCont] >= 2 ? 18 : kNgramHitWindow;
    // Combo length: 3+ press chunks x m, single presses x 1/sqrt(m)
    t.presses3 = step_mul(s[kCmbLen]);
    t.single = 1.0f / std::sqrt(t.presses3);
    // Variety: + no-repeat 4 / 3 / 2 with close 0.6 / 0.5 / 0.4; - temperature x0.9 a step (lane 2 floors the temperature at 0.8)
    if (s[kVar] > 0) { static const int kN[] = { 4, 3, 2 }; static const float kC[] = { 0.6f, 0.5f, 0.4f }; t.no_repeat = kN[s[kVar] - 1]; t.repeat_close = kC[s[kVar] - 1]; }
    else if (s[kVar] < 0) t.temp_mul = (float)std::pow(0.9, -s[kVar]);
    // Risk: Bold = temperature +10 % a step, punish learning 10 points less strict a step (x100 units), Heavy and Special at close x m
    if (s[kRisk]) {
        t.temp_mul *= 1.0f + 0.1f * s[kRisk];
        t.punish_shift = (int8_t)(10 * s[kRisk]);
        t.close_heavy = step_mul(s[kRisk]);
    }
    // Range: > 0 Rushdown (toward at mid and far x m, attacks at close x m); < 0 Zoner (far: Special, side and away x m; close: away x m)
    if (s[kRange]) {
        const float m = step_mul(s[kRange] < 0 ? -s[kRange] : s[kRange]);
        if (s[kRange] > 0) {
            t.dir_band[1][0] *= m; t.dir_band[2][0] *= m;
            for (int c : kAttack) t.cls_band[0][c] *= m;
        } else {
            t.cls_band[2][kSpecial] *= m; t.dir_band[2][1] *= m; t.dir_band[2][2] *= m;
            t.dir_band[0][2] *= m;
        }
    }
    for (int i = 0; i < 4; i++) t.lvl[i] = p.lvl[i];
    for (const FamilyRule& r : p.fam) if (r.family && !detail::rule_default(r)) t.fam.push_back(r);
    bool any = !t.fam.empty();
    for (int i = 0; i < kSliders; i++) any |= s[i] != 0;
    for (int i = 0; i < 4; i++) any |= !level_default(p.lvl[i]);
    t.on = any;   // all neutral: off, the Policy plays exactly as with no tune
    tune_clamp(&t);
    return t;
}

// ---- NEXT VERSION (types only, so other lanes' interfaces compile; no logic yet) ----
// The .jgsel training-data selection (design 2.2 / 11.2). parse_sel / save_sel arrive with the C++ builder.
struct Selection {
    int character = -1;
    std::vector<int> opponents;        // empty = all
    int against = 0;                   // 0 players and CPU, 1 players only, 2 CPU only
    int cpu_stars = 0;                 // 0 all, 3, 4
    bool local_only = false;
    int results = 0;                   // 0 all, 1 wins only, 2 wins and close losses
    int short_secs = 45;               // 0 off, 45, 90
    bool leave_out_ghosts = false;
    int recent = 1;                    // 0 off, 1 light (half-life 90 days), 2 strong (30 days)
    std::vector<std::pair<std::string, float>> recs;   // file name, weight (0.5 / 1 / 2; <= 0 = left out)
    std::vector<std::string> other;
};

}  // namespace jgp
