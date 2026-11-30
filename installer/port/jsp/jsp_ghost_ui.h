// jsp_ghost_ui.h -- ENHANCEMENT (offline only, off until the player opens it): the Ghost Workshop's model (ghost creative control, lane 5;
// GHOST_CREATIVE_CONTROL_DESIGN.md sections 7.6-7.9, 10, 10A, L.2 jsp_ghost_ui.h). Pure: no game, toolkit or Windows calls, so
// installer/tools/ghost_ui_test.cpp walks every key path on the host against a fake Host. The glue (feat_ghost_training.cpp, lane 4)
// implements Host and owns one Model; the painter and the pad (feat_training_menu.cpp + jsp_train_skin.h, lane 5) read and drive it.
//
// FIRST VERSION (the owner 2026-11-30, design 13.S: "yes first version with notes about what the next version will have"):
//   - Simple page: Style (Like me, My best, More aggressive, Defensive, Combo heavy), Aggression / Defence / Combos sliders that show the
//     suggested step, Original play (the meter), "Preview" (the live before / after reply bars), Use suggested, Reset to suggested,
//     and one "Coming next" row whose card lists the next version in player words;
//   - Suggested page: every suggestion from the player's own matches (Cross does it, Triangle "Why?", Square the ghost part), the
//     "Not enough data yet" lines, Use suggested;
//   - the Why? card (screen 4) with the player's own two numbers, sample sizes and the one or two actions;
//   - the 4-step guided setup (screen 5) the first time the player's own ghost is opened;
//   - every word, help line and tooltip (ASCII, at most 90 letters: jgt::tip).
// The Advanced pages (Style, Moves, Levels, Identity, Training data, Drills) are NOT shown in this version (never shown broken); screens 1-3
// (alias grid, icon picker, rebuild progress) keep their numbers for the next version.
//
// The rules every control follows (design 9): edits only re-weight the ghost's own choices (lane 2 does that); a change that would take
// Original play under 60 % is refused here with "That would take Original play under 60%."; Full stays the player's best (it is
// lane 3's compile, not a row here). In a ghost match the changes ask once, when the Workshop closes, to restart the match (owner rule 3).
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#include "jsp_ghost_gt.h"       // jgt::Think, reply_words, presets, tip (and through it jsp_ghost_tune.h / jsp_ghost_advice.h)
#include "jsp_ghost_profile.h"  // lane 3: jgp::Profile, apply_preset, compile
#include "jsp_ghost_reclist.h"  // lane 3: jgp::RecInfo
#include "jsp_ghost_build.h"    // lane 3: jgb::Progress
#include "jsp_ghost_drill.h"    // lane 4: jgd::DrillSpec, from_advice
#include "jsp_unit_names.h"

namespace jgw {

// ---- the glue's side (lane 4 implements it in feat_ghost_training.cpp) ---------------------------------------------------------------
struct Host {
    virtual const jgh::Ghost* ghost() = 0; virtual bool own_ghost() = 0; virtual bool in_match() = 0;
    virtual jgp::Profile& profile() = 0; virtual void profile_changed() = 0;                     // re-compile, re-arm the Policy, save
    virtual const jga::Result& advice() = 0; virtual void start_drill(const jgd::DrillSpec&) = 0;
    virtual void ask_restart(const char* why) = 0; virtual jgh::Likeness likeness_now() = 0;
    struct PreviewOut { jgt::Think plain, edited; std::string situation; };
    virtual PreviewOut preview(const jgd::DrillSpec* situation) = 0;                         // nullptr = the live situation (pause)
    virtual int rebuild(jgb::Progress** pr) = 0; virtual std::vector<jgp::RecInfo> recordings() = 0;
    virtual ~Host() {}
    // ---- additive (L.5, lane 5; every one has a default, so a Host written to L.2 alone still builds) ----
    virtual int level() { return jgt::kDefaultLevel; }                  // the level the ghost plays now (1-4), for Original play (the Still you of design 9.2)
    virtual const jgh::Ghost* house() { return nullptr; }               // the house ghost behind it (Original play counts its fill-ins)
    virtual const jgs::StatsFile* stats() { return nullptr; }           // ghost_stats.txt: the player's own numbers for the preset lines
    virtual bool setup_done() { return false; }                         // "# setup done" in ghost_progress.txt (design 7.8)
    virtual void mark_setup_done() {}
    virtual std::string player_tag() { return std::string(); }          // JSP_GHOST_NAME_P1 (the recorder's tag), "" none
    virtual bool recording_on() { return false; }                       // "Record my fights"
    virtual void set_recording(bool) {}                                 // the setup card's Cross is the consent (its text says what it does)
    virtual void fight_normal() {}                                      // setup step 4: "Fight it once at Normal" (the 3-press flow)
    // Still you of a profile not applied yet (the 60 % floor, the preset help lines): lane 2's likeness on lane 3's compile, with the house
    // ghost, at the level in play -- the same numbers likeness_now() gives once the profile is applied
    virtual double still_if(const jgp::Profile& p)
    {
        const jgh::Ghost* g = ghost();
        if (!g) return 1.0;
        const int lv = level();
        return jgh::likeness(*g, house(), jgp::compile(p, lv), lv).still_you;
    }
};

// ---- the buttons (menu buttons, never the fight key config: design 10) ----------------------------------------------------------------
// L.2 keys, plus (additive, L.5) Up / Down / Start for press()
enum Key : int { kLeft = -1, kRight = 1, kCross = 2, kSquare = 3, kTriangle = 4, kSelect = 5, kL1 = 6, kR1 = 7, kCircle = 8,
                 kUp = 9, kDown = 10, kStart = 11 };
enum Screen : int { kScrRows = 0, kScrAlias = 1, kScrIcon = 2, kScrProgress = 3, kScrWhy = 4, kScrSetup = 5 };
enum CatId : int { kCatSimple = 0, kCatSuggested = 1, kCatsV1 = 2 };
// the row kinds (the same numbers as jsp_ghost_menu_kind: 0 value, 1 action, 2 read-only, 3 locked)
enum RowKind : int { kValue = 0, kAction = 1, kInfo = 2, kLocked = 3 };
// what a row is (internal; stable while the model's gen() does not move)
enum RowType : int { R_PRESET, R_SLIDER, R_STILL, R_PREVIEW, R_USE, R_RESET, R_PRACTICE, R_NEXT, R_ADVICE, R_WAIT, R_NONE, R_SUGG_USE };
inline constexpr double kFloor = 0.60;   // Original play (design: Still you) never under this in local play (design 9.2, owner ruling 13.R 5)
// a toast that ends with the meter: the words before it are shortened first, so "Original play N%" always shows whole
inline std::string with_play(const std::string& body, double v)
{
    const std::string t = ". Original play " + jgt::pct_word(v);
    return jgt::tip(jgt::no_record(body), jgt::kTipMax - t.size()) + t;
}
inline constexpr int kSimpleSliders[3] = { jgh::kAggr, jgh::kDef, jgh::kCmbCont };   // "Combos" moves continuation and length together

inline const char* slider_label(int s) { return s == jgh::kAggr ? "Aggression" : s == jgh::kDef ? "Defence" : s == jgh::kCmbCont || s == jgh::kCmbLen ? "Combos" : "Style"; }
// the tooltips of design 7.9 (each under 90 letters with the " Triangle: Why?" ending)
inline const char* slider_tip(int s)
{
    return s == jgh::kAggr ? "More attacks and dashes in, fewer waits. Only moves you really used."
         : s == jgh::kDef ? "Guards more when you attack it, if it guarded there before."
         : "Keeps attacking after a hit like your longer combos.";
}
inline std::string step_word(int st) { char b[8]; std::snprintf(b, sizeof b, st > 0 ? "+%d" : "%d", st); return b; }
inline const char* kNextLine = "Next version: full style, moves, levels, any name and icon, training data, drills.";
// The "Coming next" card: one "Label: detail" line per thing still to come. The Training data line depends on whether this build has the
// "Rebuild my ghost" row (lane feat/ghost-cc-rb): with it, rebuilding is here already and what is still to come is picking the matches.
inline constexpr int kNextCount = 7;
inline const char* const kRebuildRowLabel = "Rebuild my ghost";   // the rebuild lane's row label (jgt::rebuild_label())
inline const char* next_card_line(int i, bool rebuild_row)
{
    static const char* const t[kNextCount] = {
        "Full style: combo length, variety, risk, zoner or rushdown",
        "Moves: ban or favour any move you used",
        "Levels: a style for Easy, Normal and Hard",
        "Name and icon: type any name, pick any icon for your ghost",
        "",
        "Drills: pick the spot and the goal, save your own",
        "Wake-up and punish: what it does on wake-up and after a block" };
    if (i == 4) return rebuild_row ? "Training data: pick exactly which matches it learns from" : "Training data: pick your matches, rebuild in game";
    return i >= 0 && i < kNextCount ? t[i] : "";
}

inline jgt::Think tuned_think(const jgh::Ghost& g, const jgh::Ghost* house, const jgh::Tune* t, const uint8_t f[jgh::kFeats], int level);

class Model {
public:
    explicit Model(Host* h) : h_(h) { refresh(); }

    // ---- L.2 ----
    int cats() const { return kCatsV1; }
    const char* cat_name(int c) const { return c == kCatSuggested ? "Suggested" : "Simple"; }
    int rows() const { return int(rows_.size()); }
    int cat(int row) const { return ok(row) ? rows_[size_t(row)].cat : 0; }
    int kind(int row) const;
    std::string label(int row) const;
    std::string value(int row) const;
    std::string help(int row) const;
    void key(int row, Key k);
    int screen() const { return card_on_ ? kScrWhy : setup_ ? kScrSetup : kScrRows; }
    struct Visual { int slider_step = 0, suggested_step = 0; bool suggested = false; double meter = -1; int toast = 0;
                    // additive (L.5): the value arrow that would cross the 60 % floor (or the end) is dimmed; dim = shown, not in use
                    bool floor_lo = false, floor_hi = false, dim = false; };
    Visual visual(int row) const;

    // ---- additive (L.5, lane 5): the Workshop's own cursor, open / close, and what the painter shows ----
    void open();                                   // My Ghost...: the guided setup first when it is due, else the Simple page
    void close();                                  // Circle out, Start, or a drill started (a match asks to restart once)
    bool is_open() const { return open_; }
    bool active() const { return open_ || card_on_; }   // the menu routes the pad here (a Why? card can come from the after-match panel)
    void press(Key k);                             // whole-screen input: Up / Down / L1 / R1 / Circle move, everything else key(sel_row)
    int sel_cat() const { return cat_; }
    int sel_row() const { return sel_; }           // a row index (rows()), -1 none
    int focus() const { return focus_; }           // 0 the category list, 1 the rows
    int gen() const { return gen_; }               // moves on every change the painter must show
    std::vector<int> rows_of(int c) const { std::vector<int> v; for (int i = 0; i < rows(); i++) if (rows_[size_t(i)].cat == c) v.push_back(i); return v; }
    int row_type(int row) const { return ok(row) ? rows_[size_t(row)].t : -1; }
    int row_slider(int row) const { return ok(row) && rows_[size_t(row)].t == R_SLIDER ? rows_[size_t(row)].i : -1; }
    void refresh();                                // the advice or the ghost changed (the glue calls it; open() and press() do too)
    // the after-match panel's Advice rows (jgt::G_ADV1..3): Cross does it, Triangle opens its Why? card, Square the ghost part
    void advice_key(int i, Key k);
    // the Why? card (screen 4)
    struct Card { int kind = 0;                    // 0 advice, 1 "Coming next"
                  std::string title, from, big_a, big_b, label_a, label_b, size_a, size_b, act1, act2;
                  double pa = 0, pb = 0; bool bars = false; std::vector<std::string> lines; };
    const Card& card() const { return card_; }
    // the guided setup (screen 5)
    struct Setup { int step = 0, steps = 4; std::string title, body, body2, take, change, back; };
    Setup setup() const;
    int setup_step() const { return setup_; }
    // the toast (the game's notice window, 2 s): its words and a serial that moves with each new one
    const std::string& toast_text() const { return toast_; }
    int toast_serial() const { return toast_n_; }
    // "Your ghost here": the top 3 replies in the chosen situation, before (plain) and after (edited) the edits
    struct Bars { std::string situation; int n = 0; std::string words[3]; double plain[3] = {}, edited[3] = {}; bool plain_known[3] = {}; bool ok = false; };
    Bars bars() const;
    // design 10A.1's showcase situations: the ghost's best-covered table keys (most-seen first, up to 4), as features. The Preview uses
    // them whenever the glue has no live answer for the chosen spot (no fight running, another ghost armed, a spot it never saw).
    struct Spot { uint8_t f[jgh::kFeats]; uint32_t total = 0; };
    std::vector<Spot> showcase() const;
    int preview_situation() const { return sit_; }
    double still_you() const { return h_ ? h_->likeness_now().still_you : 1.0; }
    std::string ghost_name() const;                // the profile's name, else the ghost's alias
    int portrait() const { if (!h_) return -1; const jgp::Profile& p = h_->profile(); if (p.icon_char >= 0) return p.icon_char; const jgh::Ghost* g = h_->ghost(); return g ? int(g->character) : -1; }
    int portrait_costume() const { if (!h_) return 0; const jgp::Profile& p = h_->profile(); if (p.icon_char >= 0) return p.icon_costume; const jgh::Ghost* g = h_->ghost(); return g && g->costume != 0xFFFF ? int(g->costume) : 0; }
    bool own() const { return h_ && h_->own_ghost(); }
    // the extra buttons a row takes now (jgt::RowKeys: 1 Square, 2 Triangle, 4 Select), for the guide strip
    int row_keys(int row) const
    {
        if (!ok(row)) return 0;
        const RowSpec& r = rows_[size_t(row)]; int k = 0;
        const bool any = !advice_list().empty();
        k |= jgt::kKeySelect;   // Reset to suggested works from every row (then Cross)
        if (r.cat == kCatSimple && any && r.t != R_RESET && r.t != R_NEXT) k |= jgt::kKeySquare;
        if (r.t == R_SLIDER && slider_advice(r.i)) k |= jgt::kKeyTriangle | jgt::kKeySquare;
        if (r.t == R_NEXT) k |= jgt::kKeyTriangle;
        if (r.t == R_ADVICE) { const jga::Advice* a = adv(r.i); k |= jgt::kKeyTriangle; if (a && a->slider >= 0) k |= jgt::kKeySquare; }
        return k;
    }
    bool reset_asked() const { return reset_ask_; }
    // the guide strip: only the buttons that do something on this screen. glyph: 0 Cross, 1 Circle, 2 L1, 3 Left / Right, 4 Square,
    // 5 Triangle, 6 Select, 7 R1 (jptskin::WsKey's numbers)
    struct GuideKey { int glyph; std::string word; };
    std::vector<GuideKey> guide() const;
    bool restart_due() const { return dirty_; }
    // the steps a profile would give, and its Still you (pure: lane 2's likeness on lane 3's compile)
    double still_if(const jgp::Profile& p) const;

private:
    struct RowSpec { int t, cat, i; };
    bool ok(int row) const { return row >= 0 && row < rows(); }
    const jga::Advice* adv(int i) const { const std::vector<jga::Advice>& v = advice_list(); return i >= 0 && i < (int)v.size() ? &v[size_t(i)] : nullptr; }
    const std::vector<jga::Advice>& advice_list() const;   // every suggestion (Result::all when lane 1 filled it, else top), at most 8
    const jga::Advice* slider_advice(int s) const;
    int shown_preset() const;                       // the Style row's preset (an index of jgt::kPresetIds; -1 custom)
    void apply_preset(int idx, bool toast);
    bool set_slider(int s, int step, bool toast);   // false: refused (60 % floor or the end)
    void use_suggested(bool toast);
    int suggest_into(jgp::Profile* q, int* refused) const;
    void reset_to_suggested();
    void commit(const jgp::Profile& p, const std::string& toast);
    void say(const std::string& t) { toast_ = jgt::tip(jgt::no_record(t)); toast_n_++; gen_++; }
    void open_card_advice(const jga::Advice& a);
    void open_card_next();
    void do_advice(const jga::Advice& a, bool ghost_part);
    void setup_key(Key k);
    void setup_finish();
    std::vector<std::string> names() const;
    std::string preset_help(int idx) const;
    std::string steps_words(const int8_t from[jgh::kSliders], const int8_t to[jgh::kSliders]) const;
    void move_sel(int dir);
    int first_of(int c) const { for (int i = 0; i < rows(); i++) if (rows_[size_t(i)].cat == c) return i; return -1; }

    Host* h_;
    std::vector<RowSpec> rows_;
    bool open_ = false, card_on_ = false, card_from_ws_ = false, reset_ask_ = false, dirty_ = false;
    int cat_ = kCatSimple, sel_ = -1, focus_ = 1, gen_ = 1, sit_ = 0, pending_preset_ = -2;
    int floor_dir_ = 0, floor_slider_ = -1;         // the last refused slider move (its help line says why)
    Card card_; const jga::Advice* card_adv_ = nullptr; jga::Advice card_copy_{};
    int setup_ = 0, name_i_ = 0, style_i_ = 0;
    std::string toast_; int toast_n_ = 0;
};

// ======================================================================================================================================
inline const std::vector<jga::Advice>& Model::advice_list() const
{
    static const std::vector<jga::Advice> none;
    if (!h_) return none;
    const jga::Result& r = h_->advice();
    return r.all.empty() ? r.top : r.all;
}
inline const jga::Advice* Model::slider_advice(int s) const
{
    for (const jga::Advice& a : advice_list()) {
        if (a.slider < 0) continue;
        const bool same = a.slider == s || (s == jgh::kCmbCont && a.slider == jgh::kCmbLen);
        if (same) return &a;
    }
    return nullptr;
}
inline double Model::still_if(const jgp::Profile& p) const { return h_ ? h_->still_if(p) : 1.0; }
inline std::string Model::ghost_name() const
{
    if (!h_) return "Ghost";
    const jgp::Profile& p = h_->profile();
    if (!p.name.empty()) return p.name;
    const jgh::Ghost* g = h_->ghost();
    return g && !g->alias.empty() ? g->alias : std::string("Your ghost");
}

inline void Model::refresh()
{
    const int keep_t = row_type(sel_), keep_i = ok(sel_) ? rows_[size_t(sel_)].i : 0, keep_c = cat_;
    rows_.clear();
    if (!h_) return;
    // Simple
    rows_.push_back({ R_PRESET, kCatSimple, 0 });
    for (int s : kSimpleSliders) rows_.push_back({ R_SLIDER, kCatSimple, s });
    rows_.push_back({ R_STILL, kCatSimple, 0 });
    rows_.push_back({ R_PREVIEW, kCatSimple, 0 });
    rows_.push_back({ R_USE, kCatSimple, 0 });
    rows_.push_back({ R_RESET, kCatSimple, 0 });
    if (!h_->own_ghost()) rows_.push_back({ R_PRACTICE, kCatSimple, 0 });
    rows_.push_back({ R_NEXT, kCatSimple, 0 });
    // Suggested
    const std::vector<jga::Advice>& av = advice_list();
    const int na = std::min<int>(8, int(av.size()));
    for (int i = 0; i < na; i++) rows_.push_back({ R_ADVICE, kCatSuggested, i });
    const std::vector<jga::Waiting>& w = h_->advice().waiting;
    for (int i = 0; i < int(w.size()) && i < 6; i++) rows_.push_back({ R_WAIT, kCatSuggested, i });
    if (!na && w.empty()) rows_.push_back({ R_NONE, kCatSuggested, 0 });
    if (na) rows_.push_back({ R_SUGG_USE, kCatSuggested, 0 });
    // the cursor stays on the same row when it is still there
    sel_ = -1;
    for (int i = 0; i < rows() && keep_t >= 0; i++) if (rows_[size_t(i)].t == keep_t && rows_[size_t(i)].i == keep_i && rows_[size_t(i)].cat == keep_c) sel_ = i;
    if (sel_ < 0) sel_ = first_of(cat_);
    if (sel_ < 0) { cat_ = kCatSimple; sel_ = first_of(cat_); }
    gen_++;
}

inline int Model::kind(int row) const
{
    if (!ok(row)) return kInfo;
    const RowSpec& r = rows_[size_t(row)];
    switch (r.t) {
    case R_PRESET: case R_SLIDER: case R_PREVIEW: return kValue;
    case R_USE: case R_SUGG_USE: return advice_list().empty() ? kInfo : kAction;
    case R_RESET: case R_NEXT: case R_ADVICE: return kAction;
    default: return kInfo;
    }
}
inline std::string Model::label(int row) const
{
    if (!ok(row)) return "";
    const RowSpec& r = rows_[size_t(row)];
    switch (r.t) {
    case R_PRESET: return "Style";
    case R_SLIDER: return slider_label(r.i);
    case R_STILL: return "Original play";
    case R_PREVIEW: return "Preview";
    case R_USE: case R_SUGG_USE: return "Use suggested";
    case R_RESET: return "Reset to suggested";
    case R_PRACTICE: return "Tuned for your practice";
    case R_NEXT: return "Coming next";
    case R_ADVICE: { const jga::Advice* a = adv(r.i); return a ? jgt::advice_label(*a, r.i) : std::string("Advice"); }
    case R_WAIT: { const std::vector<jga::Waiting>& w = h_->advice().waiting; return r.i < (int)w.size() && w[size_t(r.i)].stat ? jgt::tip(std::string("Waiting: ") + w[size_t(r.i)].stat, 28) : std::string("Not enough data yet"); }
    case R_NONE: return "No suggestions yet";
    default: return "";
    }
}
inline int Model::shown_preset() const
{
    if (pending_preset_ >= -1) return pending_preset_;
    return jgt::preset_index(h_->profile().preset);
}
inline std::string Model::value(int row) const
{
    if (!ok(row)) return "";
    const RowSpec& r = rows_[size_t(row)];
    const jgp::Profile& p = h_->profile();
    switch (r.t) {
    case R_PRESET: { const int i = shown_preset(); std::string v = i >= 0 ? jgt::preset_name(jgt::kPresetIds[i]) : "Custom";
                     if (i == 1 && !h_->advice().my_best_ok) v += ": not yet"; return v; }
    case R_SLIDER: { std::string v = step_word(p.step[r.i]); const jga::Advice* a = slider_advice(r.i);
                     if (a) v += a->step == p.step[r.i] ? "  Suggested" : "  (Suggested " + step_word(std::clamp(a->step, -3, 3)) + ")"; return v; }
    case R_STILL: return jgt::pct_word(still_you()) + "  min 60%";
    case R_PREVIEW: { static const char* const n[4] = { "Right now", "Close range", "Mid, you attack", "Far range" }; return n[sit_ & 3]; }
    case R_USE: case R_SUGG_USE: { const int n = int(advice_list().size()); int g = 0; for (const jga::Advice& a : advice_list()) if (a.slider >= 0) g++;
                                   if (!n) return "None yet"; return g ? "Apply " + std::to_string(g) : std::string("Nothing to set"); }
    case R_RESET: return reset_ask_ ? "Cross: yes" : "Select";
    case R_PRACTICE: return "Not your ghost";
    case R_NEXT: return "See the list";
    case R_ADVICE: { const jga::Advice* a = adv(r.i); return a ? jgt::tip(a->action_word.empty() ? (a->ghost_word.empty() ? std::string("Why?") : a->ghost_word) : a->action_word, 26) : std::string(); }
    case R_WAIT: { const std::vector<jga::Waiting>& w = h_->advice().waiting; if (r.i >= (int)w.size()) return "";
                   return std::to_string(w[size_t(r.i)].have) + " of " + std::to_string(w[size_t(r.i)].need); }
    case R_NONE: return "-";
    default: return "";
    }
}
inline std::string Model::preset_help(int idx) const
{
    if (idx < 0) return "Custom: your own slider settings. Left / Right: a preset.";
    const std::string id = jgt::kPresetIds[idx];
    const jga::Result& r = h_->advice();
    if (idx == 1 && !r.my_best_ok) return "My best: not enough data yet (5 counted matches). Like me until then.";
    jgp::Profile q = h_->profile();
    int8_t best[jgh::kSliders] = {}; for (int i = 0; i < jgh::kSliders; i++) best[i] = jgp::clamp_step(r.my_best_steps[i]);
    jgp::apply_preset(&q, id, idx == 1 ? best : nullptr);
    const std::string head = std::string(jgt::preset_name(id)) + ": ", tail = " Original play " + jgt::pct_word(still_if(q)) + ".";
    // the player's own numbers (lane 1's measure / preset_line), only the ones this preset changes (Like me: as recorded)
    std::string line;
    if (const jgs::StatsFile* f = h_->stats()) {
        jga::Measured m = jga::measure(*f, h_->ghost() ? int(h_->ghost()->character) : -1);
        int st[jgh::kSliders] = {}; for (int i = 0; i < jgh::kSliders; i++) st[i] = q.step[i];
        if (idx != 0) {   // keep only the lines whose slider moves
            if (!st[jgh::kAggr]) m.attack = jgs::Counter(); if (!st[jgh::kDef]) m.guard = jgs::Counter(); if (!st[jgh::kCmbCont]) m.cont = jgs::Counter();
            if (!st[jgh::kRisk]) m.punished = jgs::Counter(); if (!st[jgh::kRange]) m.close_s = jgs::Counter();
        }
        line = jga::preset_line(m, st);
        if (line.rfind("Not enough", 0) == 0) line.clear();
    }
    if (line.empty()) {
        if (idx == 0) return "Like me: plays just as you did, nothing changed. Original play 100%.";
        line = steps_words(h_->profile().step, q.step);
        if (line.empty()) line = "the same as now";
    }
    // whole pieces of the line, as many as fit in the help bar
    std::string out = head;
    size_t a = 0; bool any = false;
    while (a < line.size()) {
        size_t b = line.find(", ", a); if (b == std::string::npos) b = line.size();
        const std::string seg = line.substr(a, b - a);
        if (out.size() + (any ? 2 : 0) + seg.size() + tail.size() > jgt::kTipMax) break;
        out += (any ? ", " : "") + seg; any = true; a = b + 2;
    }
    if (!any) out += jgt::tip(line, jgt::kTipMax - head.size() - tail.size());
    return jgt::tip(out + "." + tail);
}
// what changed, in short words: "Aggression +2, Defence -1, Combos +1, Bold 1, Rushdown 1"
inline std::string Model::steps_words(const int8_t from[jgh::kSliders], const int8_t to[jgh::kSliders]) const
{
    std::string s;
    for (int k : { (int)jgh::kAggr, (int)jgh::kDef, (int)jgh::kCmbCont, (int)jgh::kRisk, (int)jgh::kRange, (int)jgh::kVar }) {
        if (from[k] == to[k] && (k != jgh::kCmbCont || from[jgh::kCmbLen] == to[jgh::kCmbLen])) continue;
        const int st = to[k];
        if (!s.empty()) s += ", ";
        if (k == jgh::kRisk) s += st ? std::string(st < 0 ? "Safe " : "Bold ") + std::to_string(std::abs(st)) : std::string("Risk 0");
        else if (k == jgh::kRange) s += st ? std::string(st < 0 ? "Zoner " : "Rushdown ") + std::to_string(std::abs(st)) : std::string("Range 0");
        else if (k == jgh::kVar) s += "Variety " + step_word(st);
        else s += std::string(slider_label(k)) + " " + step_word(st);
    }
    return s;
}
inline std::string Model::help(int row) const
{
    if (!ok(row)) return "";
    const RowSpec& r = rows_[size_t(row)];
    switch (r.t) {
    case R_PRESET: return preset_help(shown_preset());
    case R_SLIDER:
        if (floor_slider_ == r.i && floor_dir_) return "That would take Original play under 60%.";
        return jgt::tip(std::string(slider_tip(r.i)) + (slider_advice(r.i) ? " Triangle: Why?" : ""));
    case R_STILL: return "How much of this ghost's play is still its player's own. Edits stop at 60%.";
    case R_PREVIEW: return "How often your ghost picks each move here, now and after edits. Left/Right: next spot.";
    case R_USE: case R_SUGG_USE: return advice_list().empty() ? "No suggestions yet: they need more of your ghost matches." : "Sets each slider to its suggested step, worked out from your own matches.";
    case R_RESET: return reset_ask_ ? "Cross: set every slider to its suggested step. Any other button: cancel."
                                    : "Sets every slider to its suggested step, and 0 where there is none.";
    case R_PRACTICE: return "Another player's ghost: your edits apply to your practice only, never shared.";
    case R_NEXT: return kNextLine;
    case R_ADVICE: { const jga::Advice* a = adv(r.i); return a ? jgt::tip(jgt::no_record(a->headline)) : std::string(); }
    case R_WAIT: { const std::vector<jga::Waiting>& w = h_->advice().waiting; return r.i < (int)w.size() ? jgt::tip(jgt::no_record(w[size_t(r.i)].text)) : std::string(); }
    case R_NONE: return "No suggestions yet: they need more of your ghost matches.";
    default: return "";
    }
}
inline Model::Visual Model::visual(int row) const
{
    Visual v; v.toast = toast_n_;
    if (!ok(row)) return v;
    const RowSpec& r = rows_[size_t(row)];
    const jgp::Profile& p = h_->profile();
    if (r.t == R_SLIDER) {
        v.slider_step = p.step[r.i];
        if (const jga::Advice* a = slider_advice(r.i)) { v.suggested = true; v.suggested_step = std::clamp(a->step, -3, 3); }
        // the arrow toward the end, or toward a step under the 60 % floor, is dimmed (only worked out for the row the cursor is on)
        v.floor_lo = v.slider_step <= -3; v.floor_hi = v.slider_step >= 3;
        if (row == sel_) {
            for (int d : { -1, 1 }) {
                const int ns = v.slider_step + d; if (ns < -3 || ns > 3) continue;
                jgp::Profile q = p; if (r.i == jgh::kCmbCont) jgp::set_simple_combos(&q, ns); else q.step[r.i] = (int8_t)ns;
                if (still_if(q) < kFloor) (d < 0 ? v.floor_lo : v.floor_hi) = true;
            }
        }
    } else if (r.t == R_STILL) v.meter = still_you();
    else if (r.t == R_PRESET) v.dim = shown_preset() == 1 && !h_->advice().my_best_ok;
    else if (r.t == R_WAIT || r.t == R_NONE) v.dim = true;
    return v;
}

// ---- changes ----
inline void Model::commit(const jgp::Profile& p, const std::string& toast)
{
    h_->profile() = p;
    h_->profile_changed();
    if (h_->in_match()) dirty_ = true;
    if (!toast.empty()) say(toast); else gen_++;
}
inline bool Model::set_slider(int s, int step, bool toast)
{
    if (step < -3 || step > 3) return false;
    jgp::Profile q = h_->profile();
    if (q.step[s] == step && (s != jgh::kCmbCont || q.step[jgh::kCmbLen] == step)) return true;
    const int dir = step > q.step[s] ? 1 : -1;
    if (s == jgh::kCmbCont) jgp::set_simple_combos(&q, step); else { q.step[s] = (int8_t)step; q.preset = "custom"; }
    if (still_if(q) < kFloor) { floor_slider_ = s; floor_dir_ = dir; gen_++; return false; }
    floor_slider_ = -1; floor_dir_ = 0;
    // the steps of one of the Simple presets again: its name comes back ("Like me" after moving everything back to 0)
    for (int i = 0; i < jgt::kSimplePresets; i++) {
        if (i == 1 && !h_->advice().my_best_ok) continue;
        jgp::Profile t = q; t.preset = jgt::kPresetIds[i];
        if (jgp::steps_match_preset(t)) { q.preset = t.preset; break; }
    }
    pending_preset_ = -2;
    std::string msg;
    if (toast) {
        const jga::Advice* a = slider_advice(s);
        if (a && std::clamp(a->step, -3, 3) == step) msg = with_play(std::string(slider_label(s)) + " " + step_word(step) + ": the suggested step", still_if(q));
    }
    commit(q, msg);
    return true;
}
inline void Model::apply_preset(int idx, bool toast)
{
    if (idx < 0 || idx >= jgt::kPresets) return;
    const jga::Result& r = h_->advice();
    if (idx == 1 && !r.my_best_ok) { pending_preset_ = idx; gen_++; return; }   // shown dim, nothing applied (its help says why)
    jgp::Profile q = h_->profile();
    int8_t best[jgh::kSliders] = {};
    if (idx == 1) { for (int i = 0; i < jgh::kSliders; i++) best[i] = jgp::clamp_step(r.my_best_steps[i]); std::copy(best, best + jgh::kSliders, q.best); q.best_ok = true; }
    const jgp::Profile before = q;
    jgp::apply_preset(&q, jgt::kPresetIds[idx], idx == 1 ? best : nullptr);
    const double sy = still_if(q);
    if (sy < kFloor) { pending_preset_ = -2; say("That would take Original play under 60%."); return; }
    pending_preset_ = -2; floor_slider_ = -1; floor_dir_ = 0;
    std::string msg;
    if (toast) {
        const std::string w = steps_words(before.step, q.step);
        msg = with_play(std::string(jgt::preset_name(jgt::kPresetIds[idx])) + (w.empty() ? std::string() : ": " + w), sy);
    }
    commit(q, msg);
}
// the ghost-tuning suggestions on top of q (best ranked first; one per slider; a step that would cross the floor is left out)
inline int Model::suggest_into(jgp::Profile* q, int* refused) const
{
    bool done[jgh::kSliders] = {}; int applied = 0; *refused = 0;
    for (const jga::Advice& a : advice_list()) {
        if (a.slider < 0 || a.slider >= jgh::kSliders) continue;
        const int s = a.slider == jgh::kCmbLen ? jgh::kCmbCont : a.slider;
        if (done[s]) continue;
        done[s] = true;
        jgp::Profile t = *q; const int st = std::clamp(a.step, -3, 3);
        if (s == jgh::kCmbCont) jgp::set_simple_combos(&t, st); else { t.step[s] = (int8_t)st; t.preset = "custom"; }
        if (still_if(t) < kFloor) { (*refused)++; continue; }
        *q = t; applied++;
    }
    return applied;
}
inline void Model::use_suggested(bool toast)
{
    jgp::Profile q = h_->profile(); const jgp::Profile before = q;
    int refused = 0;
    if (!suggest_into(&q, &refused)) {
        say(advice_list().empty() ? "No suggestions yet: they need more of your ghost matches" : refused ? "That would take Original play under 60%." : "Nothing to set: these suggestions are drills");
        return;
    }
    pending_preset_ = -2;
    const std::string w = steps_words(before.step, q.step);
    commit(q, toast ? with_play(w.empty() ? std::string("Suggestions applied") : "Suggested: " + w, still_if(q)) : std::string());
}
inline void Model::reset_to_suggested()
{
    reset_ask_ = false;
    jgp::Profile q = h_->profile();
    for (int i = 0; i < jgh::kSliders; i++) q.step[i] = 0;
    q.preset = "like_me";
    int refused = 0;
    if (suggest_into(&q, &refused)) { pending_preset_ = -2; commit(q, with_play("Sliders set to the suggested steps", still_if(q))); }
    else { pending_preset_ = -2; commit(q, "Back to Like me: no suggested steps yet"); }
}
inline void Model::do_advice(const jga::Advice& a, bool ghost_part)
{
    if (ghost_part || a.act == jga::kActSlider) {
        if (a.slider < 0) { say("This one is a drill: Cross starts it"); return; }
        const int s = a.slider == jgh::kCmbLen ? jgh::kCmbCont : a.slider;
        if (!set_slider(s, std::clamp(a.step, -3, 3), false)) { say("That would take Original play under 60%."); return; }
        say(with_play(a.ghost_word.empty() ? std::string(slider_label(s)) + " " + step_word(a.step) : a.ghost_word, still_you()));
        return;
    }
    if (a.act == jga::kActDrill) {
        const jgh::Ghost* g = h_->ghost();
        h_->start_drill(jgd::from_advice(a, g ? int(g->character) : -1));
        card_on_ = false;
        close();
        return;
    }
    say("Nothing to do for this one yet");
}

// ---- the Why? card ----
inline void Model::open_card_advice(const jga::Advice& a)
{
    card_copy_ = a; card_adv_ = &card_copy_;
    Card c; c.kind = 0;
    const std::string lab = jgt::advice_label(a, 0);
    c.title = lab.rfind("Advice", 0) == 0 ? std::string("Why this suggestion") : lab;
    if (a.ev.d_a || a.ev.d_b) {
        c.bars = true;
        c.pa = a.ev.d_a ? double(a.ev.n_a) / a.ev.d_a : 0; c.pb = a.ev.d_b ? double(a.ev.n_b) / a.ev.d_b : 0;
        c.big_a = jgt::pct_word(c.pa); c.big_b = jgt::pct_word(c.pb);
        c.size_a = std::to_string(a.ev.n_a) + " of " + std::to_string(a.ev.d_a); c.size_b = std::to_string(a.ev.n_b) + " of " + std::to_string(a.ev.d_b);
        c.label_a = jgt::no_record(a.ev.side_a && *a.ev.side_a ? a.ev.side_a : "recent matches");
        c.label_b = jgt::no_record(a.ev.side_b && *a.ev.side_b ? a.ev.side_b : "your best matches");
        // lane 1 (610ee7d): matches -1 = no count shown (won-vs-lost sides: never a win / loss count, owner 2026-11-30)
        const int m = a.ev.matches_a < 0 || a.ev.matches_b < 0 ? -1 : std::max(a.ev.matches_a, a.ev.matches_b);
        if (m > 0) c.from = "(from your " + std::to_string(m) + " ghost match" + (m == 1 ? "" : "es") + ")";
    }
    // the card text: lane 1's why, cut at sentences into lines the card wraps (never a number the player did not make: it is lane 1's)
    // the owner 2026-11-30: never a win / loss count or record on a card ("your 4 wins" reads "the matches you won"); the play numbers stay
    std::string w = a.why.empty() ? a.headline : a.why;
    size_t s0 = 0;
    while (s0 < w.size() && c.lines.size() < 3) {
        size_t e = w.find(". ", s0); e = e == std::string::npos ? w.size() : e + 1;
        std::string l = w.substr(s0, e - s0); while (!l.empty() && l[0] == ' ') l.erase(0, 1);
        if (!l.empty()) c.lines.push_back(jgt::tip(jgt::no_record(l), 120));
        s0 = e;
    }
    if (a.act == jga::kActDrill) { c.act1 = a.action_word.empty() ? "Practice this" : a.action_word; c.act2 = a.slider >= 0 ? a.ghost_word : std::string(); }
    else if (a.slider >= 0) c.act1 = a.ghost_word.empty() ? std::string(slider_label(a.slider)) + " " + step_word(a.step) : a.ghost_word;
    c.act1 = jgt::tip(c.act1, 34); c.act2 = jgt::tip(c.act2, 34);
    card_ = c; card_on_ = true; gen_++;
}
inline std::vector<Model::GuideKey> Model::guide() const
{
    const int scr = screen();
    if (scr == kScrProgress || (scr == kScrWhy && card_.kind == 3)) return { { 1, "Cancel" } };              // rebuild progress: Circle cancels, nothing else
    if (scr == kScrWhy) {
        const Card& c = card_;
        if (c.kind == 1) return { { 0, "OK" }, { 1, "Back" } };                                             // Coming next: Cross / Circle close it
        if (c.kind == 2) return { { 0, jgt::tip(c.act1.empty() ? std::string("Rebuild") : c.act1, 30) }, { 1, "Cancel" } };   // rebuild, sure?
        if (c.kind == 4) return { { 0, "OK" }, { 1, "Close" } };                                            // the rebuild result
        std::vector<GuideKey> k;                                                                            // the Why? card
        k.push_back({ 0, jgt::tip(c.act1.empty() ? std::string("OK") : c.act1, 30) });
        if (!c.act2.empty()) k.push_back({ 4, jgt::tip(c.act2, 30) });
        k.push_back({ 1, "Close" });
        return k;
    }
    if (scr == kScrSetup) {                                                                                 // the setup step's own buttons
        const Setup s = setup();
        std::vector<GuideKey> k{ { 0, s.take } };
        if (!s.change.empty()) k.push_back({ 4, s.change });
        if (!s.back.empty()) k.push_back({ 1, s.back });
        return k;
    }
    if (focus() == 0) return { { 2, "Page" }, { 0, "Pick" }, { 7, "Page" }, { 1, "Close" } };
    const int r = sel_row(), kd = kind(r), xk = row_keys(r);
    std::vector<GuideKey> k;
    if (kd == kValue) k.push_back({ 3, "Change" });
    if (kd == kAction) k.push_back({ 0, reset_asked() ? std::string("Yes, reset") : "Pick" });
    if (xk & jgt::kKeySquare) k.push_back({ 4, "Use suggested" });
    if (xk & jgt::kKeyTriangle) k.push_back({ 5, "Why?" });
    if ((xk & jgt::kKeySelect) && !reset_asked()) k.push_back({ 6, "Reset" });
    k.push_back({ 7, "Page" });
    k.push_back({ 1, "Back" });
    return k;
}
inline void Model::open_card_next()
{
    Card c; c.kind = 1; c.title = "Coming next"; c.act1 = "OK";
    bool rebuild = false;   // the rebuild row is in this build (it is listed whenever the glue allows a rebuild)
    for (int r = 0; r < rows(); r++) if (label(r) == kRebuildRowLabel) rebuild = true;
    for (int i = 0; i < kNextCount; i++) c.lines.push_back(next_card_line(i, rebuild));
    card_ = c; card_adv_ = nullptr; card_on_ = true; gen_++;
}

// ---- input ----
inline void Model::key(int row, Key k)
{
    if (!ok(row) || !h_) return;
    const RowSpec& r = rows_[size_t(row)];
    if (reset_ask_) {   // "Reset to suggested": Select asked, Cross confirms, anything else is a no
        if (k == kCross) reset_to_suggested(); else { reset_ask_ = false; gen_++; }
        return;
    }
    if (k == kSelect) { reset_ask_ = true; gen_++; return; }
    if (r.t != R_SLIDER) { floor_slider_ = -1; floor_dir_ = 0; }
    switch (r.t) {
    case R_PRESET: {
        if (k == kSquare) { use_suggested(true); return; }
        if (k != kLeft && k != kRight) return;
        int i = shown_preset(); if (i < 0) i = k == kRight ? -1 : 0;
        i = (i + (k == kRight ? 1 : jgt::kSimplePresets - 1)) % jgt::kSimplePresets;
        apply_preset(i, true);
        return; }
    case R_SLIDER: {
        const int s = r.i;
        if (k == kLeft || k == kRight) { set_slider(s, h_->profile().step[s] + (k == kRight ? 1 : -1), true); return; }
        if (k == kSquare) { const jga::Advice* a = slider_advice(s); if (!a) { say(std::string("No suggestion for ") + slider_label(s) + " yet"); return; }
                            if (!set_slider(s, std::clamp(a->step, -3, 3), false)) say("That would take Original play under 60%.");
                            else say(with_play(std::string(slider_label(s)) + " " + step_word(a->step) + ": the suggested step", still_you())); return; }
        if (k == kTriangle) { const jga::Advice* a = slider_advice(s); if (a) { card_from_ws_ = true; open_card_advice(*a); } else say(std::string("No suggestion for ") + slider_label(s) + " yet"); return; }
        return; }
    case R_PREVIEW: if (k == kLeft || k == kRight) { sit_ = (sit_ + (k == kRight ? 1 : 3)) % 4; gen_++; } return;
    case R_USE: case R_SUGG_USE: if (k == kCross || k == kSquare) use_suggested(true); return;
    case R_RESET: if (k == kCross) { reset_ask_ = true; gen_++; } return;
    case R_NEXT: if (k == kCross || k == kTriangle) { card_from_ws_ = true; open_card_next(); } return;
    case R_ADVICE: {
        const jga::Advice* a = adv(r.i); if (!a) return;
        if (k == kCross) do_advice(*a, false);
        else if (k == kTriangle) { card_from_ws_ = true; open_card_advice(*a); }
        else if (k == kSquare) do_advice(*a, true);
        return; }
    default: if (k == kSquare && r.cat == kCatSimple) use_suggested(true); return;
    }
}
inline void Model::advice_key(int i, Key k)
{
    if (!h_) return;
    const std::vector<jga::Advice>& top = h_->advice().top;
    if (i < 0 || i >= (int)top.size()) return;
    const jga::Advice a = top[size_t(i)];
    if (k == kTriangle) { card_from_ws_ = open_; open_card_advice(a); }
    else if (k == kCross) do_advice(a, false);
    else if (k == kSquare) do_advice(a, true);
}
inline void Model::move_sel(int dir)
{
    const std::vector<int> v = rows_of(cat_);
    if (v.empty()) return;
    int at = 0; for (size_t i = 0; i < v.size(); i++) if (v[i] == sel_) at = int(i);
    at = (at + dir + int(v.size())) % int(v.size());
    sel_ = v[size_t(at)]; reset_ask_ = false; floor_slider_ = -1; floor_dir_ = 0; gen_++;
}
inline void Model::press(Key k)
{
    if (!h_) return;
    if (card_on_) {   // the Why? card: Cross the first action, Square the second, Circle / Triangle close
        const bool adv_card = card_.kind == 0 && card_adv_;
        if (k == kCircle || k == kTriangle || (k == kCross && !adv_card)) { card_on_ = false; gen_++; return; }
        if (adv_card && (k == kCross || (k == kSquare && !card_.act2.empty()))) {
            const jga::Advice a = *card_adv_;
            card_on_ = false; gen_++;
            do_advice(a, k == kSquare || (k == kCross && a.act != jga::kActDrill));
        }
        return;
    }
    if (!open_) return;
    if (setup_) { setup_key(k); return; }
    if (k == kStart) { close(); return; }
    if (k == kL1 || k == kR1) { cat_ = (cat_ + (k == kR1 ? 1 : cats() - 1)) % cats(); sel_ = first_of(cat_); reset_ask_ = false; gen_++; return; }
    if (focus_ == 0) {
        if (k == kUp || k == kDown) { cat_ = (cat_ + (k == kDown ? 1 : cats() - 1)) % cats(); sel_ = first_of(cat_); gen_++; }
        else if (k == kCross || k == kRight) { focus_ = 1; if (sel_ < 0 || cat(sel_) != cat_) sel_ = first_of(cat_); gen_++; }
        else if (k == kCircle) close();
        return;
    }
    if (k == kUp || k == kDown) { if (reset_ask_) { reset_ask_ = false; } move_sel(k == kDown ? 1 : -1); return; }
    if (k == kCircle) { if (reset_ask_) { reset_ask_ = false; gen_++; return; } focus_ = 0; floor_slider_ = -1; floor_dir_ = 0; gen_++; return; }
    key(sel_, k);
}
inline void Model::open()
{
    if (!h_) return;
    open_ = true; card_on_ = false; reset_ask_ = false; pending_preset_ = -2; floor_slider_ = -1; floor_dir_ = 0;
    cat_ = kCatSimple; focus_ = 1;
    refresh();
    sel_ = first_of(cat_);
    setup_ = h_->own_ghost() && !h_->setup_done() ? 1 : 0;
    name_i_ = 0; style_i_ = h_->advice().my_best_ok ? 1 : 0;
    gen_++;
}
inline void Model::close()
{
    if (!open_ && !card_on_) return;
    open_ = false; card_on_ = false; reset_ask_ = false; setup_ = 0; pending_preset_ = -2;
    if (dirty_ && h_ && h_->in_match()) h_->ask_restart("Restart the match with these changes?");
    dirty_ = false;
    gen_++;
}

// ---- the guided setup (design 7.8): Cross takes the suggestion, Square changes it, Circle goes back a step ----
inline std::vector<std::string> Model::names() const
{
    std::vector<std::string> v;
    auto add = [&v](std::string s) { if (s.size() > 31) s.resize(31); while (!s.empty() && s.back() == ' ') s.pop_back();
                                      if (jgh::alias_ok(s) && std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s); };
    const std::string tag = h_->player_tag();
    const jgh::Ghost* g = h_->ghost();
    const char* ch = g ? jnames::fighter_name(int(g->character)) : nullptr;
    std::string chs = ch ? ch : ""; for (char& c : chs) if (c == '&') c = '-';
    if (!h_->profile().name.empty()) add(h_->profile().name);
    if (!tag.empty()) add(tag);
    if (g && !g->alias.empty()) add(g->alias);
    if (!tag.empty()) add(tag + " Ghost");
    if (!chs.empty() && !tag.empty()) add(tag + " " + chs);
    if (!chs.empty()) add("Ghost " + chs);
    if (v.empty()) add("Player 1");
    return v;
}
inline Model::Setup Model::setup() const
{
    Setup s; s.step = setup_;
    if (!setup_ || !h_) return s;
    static const char* const t[5] = { "", "Name and icon", "Recordings", "Style", "Try it" };
    s.title = std::string("Step ") + std::to_string(setup_) + " of 4: " + t[setup_];
    s.back = setup_ == 1 ? "Later" : "Back";
    const jgh::Ghost* g = h_->ghost();
    const char* ch = g ? jnames::fighter_name(int(g->character)) : nullptr;
    if (setup_ == 1) {
        const std::vector<std::string> n = names();
        s.body = "Your ghost is called " + n[size_t(name_i_) % n.size()] + (ch ? std::string(", with ") + ch + "'s icon." : std::string("."));
        s.body2 = n.size() > 1 ? "Square: another name for your ghost." : "Your ghost shows this name and icon on its card.";
        s.take = "Use this"; s.change = n.size() > 1 ? "Another name" : "";
    } else if (setup_ == 2) {
        if (h_->recording_on()) { s.body = "Record my fights is on: your offline fights keep teaching your ghost."; s.body2 = "Saved on this PC only, never uploaded."; s.take = "Next"; }
        else { s.body = "Turn on Record my fights? Your offline fights teach your ghost."; s.body2 = "Saved on this PC only, never uploaded. Off any time.";
               s.take = "Turn on"; s.change = "Not now"; }
    } else if (setup_ == 3) {
        const bool ready = h_->advice().my_best_ok;
        if (style_i_ == 1 && ready) { s.body = "My best: your ghost plays like your best matches."; s.body2 = preset_help(1); }
        else if (style_i_ == 0 && !ready) { s.body = "Not enough data yet for My best: Like me for now."; s.body2 = "Your ghost plays exactly as you did."; }
        else { s.body = std::string(jgt::preset_name(jgt::kPresetIds[style_i_])) + ": " + (style_i_ == 0 ? "your ghost plays exactly as you did." : "a style preset."); s.body2 = preset_help(style_i_); }
        s.take = std::string("Use ") + jgt::preset_name(jgt::kPresetIds[style_i_]); s.change = "Another style";
    } else {
        s.body = "Try it: fight your ghost once at Normal."; s.body2 = "Change anything later in My Ghost (Start, Ghost).";
        s.take = "Fight it"; s.change = "Later";
    }
    s.body = jgt::tip(s.body); s.body2 = jgt::tip(s.body2);
    return s;
}
inline void Model::setup_finish()
{
    setup_ = 0; h_->mark_setup_done();
    say(with_play("Your ghost is ready: " + ghost_name(), still_you()));
}
inline void Model::setup_key(Key k)
{
    if (k == kCircle) { if (setup_ > 1) setup_--; else setup_ = 0; gen_++; return; }   // step 1: Later (shown again next time)
    if (k == kSquare) {
        if (setup_ == 1) { name_i_ = (name_i_ + 1) % int(names().size()); gen_++; return; }
        if (setup_ == 2) { if (!h_->recording_on()) { setup_ = 3; gen_++; } return; }   // Not now
        if (setup_ == 3) { const bool ready = h_->advice().my_best_ok;
                           do { style_i_ = (style_i_ + 1) % jgt::kSimplePresets; } while (style_i_ == 1 && !ready); gen_++; return; }
        if (setup_ == 4) { setup_finish(); return; }   // Later: the Workshop
        return;
    }
    if (k != kCross) return;
    if (setup_ == 1) {
        jgp::Profile q = h_->profile(); const std::vector<std::string> n = names();
        q.name = n[size_t(name_i_) % n.size()];
        if (const jgh::Ghost* g = h_->ghost()) { q.icon_char = int(g->character); q.icon_costume = g->costume == 0xFFFF ? 0 : int(g->costume); }
        commit(q, ""); setup_ = 2; gen_++; return;
    }
    if (setup_ == 2) { if (!h_->recording_on()) h_->set_recording(true); setup_ = 3; gen_++; return; }
    if (setup_ == 3) { apply_preset(style_i_ == 1 && !h_->advice().my_best_ok ? 0 : style_i_, false); setup_ = 4; gen_++; return; }
    if (setup_ == 4) { setup_finish(); h_->fight_normal(); close(); return; }
}

// ---- "Your ghost here" ----
inline std::vector<Model::Spot> Model::showcase() const
{
    std::vector<Spot> out;
    const jgh::Ghost* g = h_ ? h_->ghost() : nullptr;
    if (!g) return out;
    // level 2 (range, your state, its state) reads best in words; then the finer and the coarser tables
    for (int lv : { 2, 1, 0, 3 }) {
        std::vector<const jgh::KeyEnt*> ks;
        for (const jgh::KeyEnt& k : g->keys[lv]) if (k.n && k.total) ks.push_back(&k);
        std::stable_sort(ks.begin(), ks.end(), [](const jgh::KeyEnt* a, const jgh::KeyEnt* b) { return a->total > b->total; });
        for (const jgh::KeyEnt* k : ks) {
            if (out.size() >= 4) break;
            Spot sp; sp.total = k->total;
            for (int i = 0; i < jgh::kFeats; i++) sp.f[i] = uint8_t((k->key >> (4 * i)) & 0xF);
            if (lv >= 2 && sp.f[jgh::fD] != jgh::kU) { static const uint8_t raw[3] = { 0, 2, 4 }; sp.f[jgh::fD] = sp.f[jgh::fD] <= 2 ? raw[sp.f[jgh::fD]] : jgh::kU; }
            bool dup = false; for (const Spot& o : out) dup |= std::equal(o.f, o.f + jgh::kFeats, sp.f);
            if (!dup) out.push_back(sp);
        }
        if (!out.empty()) break;
    }
    return out;
}
inline Model::Bars Model::bars() const
{
    Bars b;
    if (!h_) return b;
    jgd::DrillSpec d;
    if (const jgh::Ghost* g = h_->ghost()) d.character = int(g->character);
    const jgd::DrillSpec* sp = nullptr;
    // bands as jgd::Band: 1 Close, 2 Mid range, 3 Far
    if (sit_ == 1) { d.band = 1; sp = &d; } else if (sit_ == 2) { d.band = 2; d.your_state = jgh::kLight; sp = &d; } else if (sit_ == 3) { d.band = 3; sp = &d; }
    Host::PreviewOut o = h_->preview(sp);
    b.situation = !o.situation.empty() ? o.situation : value(-1);
    if (b.situation.empty()) { static const char* const n[4] = { "Right now", "Close range", "Mid range, you attack", "Far range" }; b.situation = n[sit_ & 3]; }
    // "Right now" on a ghost that is not the one being edited (the practice / house ghost, or no fight yet): the edited answer never moves.
    // Then, and whenever the glue has no answer, the showcase spot from the edited ghost's own tables stands in (design 10A.1).
    bool edits = false; for (int i = 0; i < jgh::kSliders; i++) edits |= h_->profile().step[i] != 0;
    bool frozen = false;
    if (sit_ == 0 && edits && o.plain.ok && o.edited.ok && o.plain.n == o.edited.n) {
        frozen = true; for (int i = 0; i < o.plain.n; i++) frozen &= o.plain.r[i].action == o.edited.r[i].action && std::fabs(o.plain.r[i].share - o.edited.r[i].share) < 1e-9;
    }
    if (!(o.edited.ok || o.plain.ok) || frozen) {
        const std::vector<Spot> sc = showcase();
        const jgh::Ghost* g = h_->ghost();
        for (size_t t = 0; g && t < sc.size(); t++) {
            const Spot& s = sc[(size_t(sit_) + t) % sc.size()];
            const int lv = h_->level();
            const jgh::Tune tune = jgp::compile(h_->profile(), lv);
            const jgt::Think p = tuned_think(*g, h_->house(), nullptr, s.f, lv), e = tuned_think(*g, h_->house(), &tune, s.f, lv);
            if (!p.ok && !e.ok) continue;
            o.plain = p; o.edited = e; b.situation = jgt::situation_words(p.ok ? p : e); break;
        }
    }
    b.situation = jgt::tip(b.situation, 60);
    const jgt::Think& e = o.edited.ok ? o.edited : o.plain;
    if (!e.ok) return b;
    b.ok = true;
    for (int i = 0; i < e.n && i < 3; i++) {
        b.words[i] = jgt::tip(jgt::reply_words(e.r[i]), 24); b.edited[i] = o.edited.ok ? e.r[i].share : 0;
        for (int j = 0; j < o.plain.n; j++) if (o.plain.ok && o.plain.r[j].action == e.r[i].action) { b.plain[i] = o.plain.r[j].share; b.plain_known[i] = true; }
        if (!b.plain_known[i] && o.plain.ok && o.plain.n > 0) b.plain[i] = o.plain.r[o.plain.n - 1].share;   // under the plain third: "under N%"
        if (!o.edited.ok) { b.edited[i] = b.plain[i]; }
        b.n++;
    }
    return b;
}
// The "What would my ghost do here?" answer with or without the edits, from lane 2's shared weights (tuned_ladder + entry_weights: the
// same numbers the Policy picks with and likeness() compares), so the bars show exactly what the ghost will do (design 8). For the glue's
// Host::preview: plain = tuned_think(g, house, nullptr, f, level), edited = tuned_think(g, house, &tune, f, level). f: jgh::features of
// the situation (the live one while paused, or one built from a DrillSpec).
inline jgt::Think tuned_think(const jgh::Ghost& g, const jgh::Ghost* house, const jgh::Tune* t, const uint8_t f[jgh::kFeats], int level)
{
    jgt::Think th;
    for (int i = 0; i < jgh::kFeats; i++) th.f[i] = f[i];
    if (house && house->character != g.character) house = nullptr;
    jgh::TuneCtx c; c.dband = f[jgh::fD]; c.opp_cls = f[jgh::fO]; c.prev_cls = f[jgh::fC] == jgh::kU ? -1 : f[jgh::fC];
    const jgh::Ghost* src = &g;
    const jgh::KeyEnt* e = jgh::tuned_ladder(t, nullptr, g, f, c, &th.level, &th.key);
    if (!e && house) { e = jgh::tuned_ladder(t, nullptr, *house, f, c, &th.level, &th.key); if (e) { src = house; th.house = true; } }
    if (!e) return th;
    double w[16] = {};
    const double sum = jgh::entry_weights(t, nullptr, *src, g, *e, jgh::tuned_temp(t, g, level), c, w);
    if (sum <= 0) return th;
    th.ok = true; th.total = e->total;
    std::vector<jgt::Reply> all;
    for (unsigned j = 0; j < e->n && j < 16; j++) {
        if (w[j] <= 0) continue;
        const jgh::Choice& ch = src->choi[e->first + j];
        jgt::Reply r; r.action = ch.action; r.count = ch.count; r.cls = src->act[ch.action].cls; r.dir = jgt::main_dir(src->act[ch.action]);
        jgt::describe(src->act[ch.action], &r); r.share = w[j] / sum;
        all.push_back(r);
    }
    std::stable_sort(all.begin(), all.end(), [](const jgt::Reply& a, const jgt::Reply& b) { return a.share > b.share; });
    for (size_t i = 0; i < all.size() && th.n < 3; i++) th.r[th.n++] = all[i];
    return th;
}

// a bar's words: "Guard 0.8s 14% to 27%"
inline std::string bar_words(const Model::Bars& b, int i)
{
    if (i < 0 || i >= b.n) return "";
    std::string s = b.words[i] + " " + (b.plain_known[i] ? jgt::pct_word(b.plain[i]) : "under " + jgt::pct_word(b.plain[i]));
    if (std::fabs(b.edited[i] - b.plain[i]) >= 0.005 || !b.plain_known[i]) s += " to " + jgt::pct_word(b.edited[i]);
    return s;
}

}  // namespace jgw
