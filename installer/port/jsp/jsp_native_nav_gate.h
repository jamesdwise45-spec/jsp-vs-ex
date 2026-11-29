// jsp_native_nav_gate.h -- FIX (test14 tester logs: 30 of 30 online-menu hand-offs stopped "by the player's input"): the pure rule of when a
// menu drive (jsp_net_native.cpp's hand-off scripts of the layout B online menus and the Discord Join drive) gives the pad back to the player,
// and what the game reads while it drives. No Windows, no game memory: installer/tools/native_nav_gate_test.cpp runs it on the host.
//
// What the logs showed: the drive stopped on the player's own fresh presses, not on noise. In a/cur:854-857 the stop at step 3 is followed in
// the same moment by "hub open": the hub opens only on a new Cross edge of the player's own buttons (jsp_online_menu.cpp pad_closed), so that
// stop was a real Cross. After the 27 stops at step 4 the game's Online Battle list closes and the main menu object goes away, exactly as it does
// when the script's own Cross picks a row of that list (b/cur:1836-1847): the player's Cross landed on the list (Rank Match, the row under the
// cursor before the script's Down). The players pressed while the game's Online Battle panel came up (it takes 1.7-2.6 s to open: the network
// context starts), because nothing told them the menus were being driven, and the old rule handed the pad back on ANY new button or stick.
//
// The rule now: while a drive runs, port 0 reads only the drive's presses (the player's buttons and left stick are held back, so a press
// cannot derail the route), and the drive stops only on a deliberate abort:
//   - a FRESH Circle (released, then pressed, after the drive started; a Circle held when it started counts only after it was let go), or
//   - the left stick held far out (kFarStick of 127) for kFarHoldMs, after it was centred once since the start.
// Other presses are ignored (counted for the log). Never the injected input: the after-match drive's live press (jsp_pick_pressing) is taken
// out of the player's buttons before the rule looks at them. The abort report itself reaches the game as read (Circle backs out of the screen,
// as the player meant). The 60 s limit and the script's own give-ups stay in jsp_net_native.cpp.
#ifndef JSP_NATIVE_NAV_GATE_H
#define JSP_NATIVE_NAV_GATE_H

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

namespace jnng {

constexpr uint16_t kCircle = 0x2000;      // (DIGITAL2 << 8) | DIGITAL1, as patch 6501 hands the buttons over
constexpr uint16_t kAbort = kCircle;      // the deliberate abort: the game's own Back
constexpr int kFarStick = 100;            // the stick's distance from 128 that counts as held far out (the menus' dead zone is 48..64)
constexpr uint64_t kFarHoldMs = 600;      // ... for this long

enum class Why { None = 0, Circle, Stick };
inline const char* why_text(Why w) { return w == Why::Circle ? "the player's Circle" : w == Why::Stick ? "the player's stick held out" : ""; }

struct Tick {
    Why abort = Why::None;     // != None: hand the pad back now (this report passes as read)
    uint16_t ignored = 0;      // fresh presses held back this report (not an abort)
};

class Gate {
public:
    // held: the player's buttons at the start (0xFFFF = not known: whatever is down at the first report counts as held); stick_centred: the
    // left stick was in its dead zone at the start (else it must come back once before it can abort).
    void start(uint16_t held, bool stick_centred, uint64_t now)
    {
        held_ = held; prev_ = 0xFFFF; stick_ok_ = stick_centred; far_since_ = 0; ignored_ = 0; started_ = now;
    }
    // One port 0 report: raw = the buttons as read (before the drive writes them), injected = presses other code added to them this report.
    Tick tick(uint16_t raw, int lx, int ly, uint16_t injected, uint64_t now)
    {
        Tick t;
        const uint16_t real = uint16_t(raw & ~injected);
        held_ = uint16_t(held_ & real);                  // let go once: free again
        const uint16_t edge = uint16_t(real & ~prev_ & ~held_);
        prev_ = real;
        if (edge & kAbort) { t.abort = Why::Circle; return t; }
        if (edge) { t.ignored = edge; ignored_++; }
        const int dx = std::abs(lx - 128), dy = std::abs(ly - 128);
        const bool far_out = dx >= kFarStick || dy >= kFarStick, centred = dx <= 48 && dy <= 48;   // (not "far": windows.h defines it away)
        if (centred) stick_ok_ = true;
        if (far_out && stick_ok_) {
            if (!far_since_) far_since_ = now ? now : 1;
            else if (now - far_since_ >= kFarHoldMs) { t.abort = Why::Stick; return t; }
        } else far_since_ = 0;
        return t;
    }
    int ignored() const { return ignored_; }

private:
    uint16_t held_ = 0, prev_ = 0xFFFF;
    bool stick_ok_ = false;
    uint64_t far_since_ = 0, started_ = 0;
    int ignored_ = 0;
};

// What port 0 reads while a drive runs (not on the abort report): the script's press while it is live, else the after-match drive's live
// press, else nothing; the left stick centred. (jspd::autopilot_pad's rule, here so the test runs it with the gate.)
inline uint16_t driven_buttons(bool scripted_live, uint16_t scripted, uint16_t injected) { return scripted_live ? scripted : injected; }

// FIX (test15 review REVIEW-MENU-DISCORD.md 1: a stalled drive kept the pad for up to 60 s): the drive's caps. A screen the route does not
// expect (a network error box whose OK is Cross: "X~sub4" then closes it and opens it again every 7 s), or a main list that never comes back,
// left the player nothing but Circle until the 60 s limit. Now the drive gives the pad back when
//   - a step has not advanced for kStepCapMs (not "J": the join has its own waits and the total; not "home": its own 15 s give-up), or
//   - a B~COND step pressed kStepCapPresses times and its condition still did not come true when the next press was due, or
//   - the whole drive ran limit_ms(script): kHandoffLimitMs for the hub's hand-offs (the nominal routes take about 17 s), kJoinLimitMs
//     for a script with a "J" step (the search may run again).
constexpr uint64_t kStepCapMs = 12000;
constexpr int kStepCapPresses = 3;
constexpr uint64_t kHandoffLimitMs = 28000;
constexpr uint64_t kJoinLimitMs = 60000;
enum class Cap { None = 0, Step, Presses, Total };
inline bool has_word(const char* script, const char* w)
{
    if (!script || !w || !*w) return false;
    const size_t n = std::strlen(w);
    for (const char* p = script; *p;) {
        while (*p == ' ') p++;
        const char* e = p;
        while (*e && *e != ' ') e++;
        if (size_t(e - p) == n && std::strncmp(p, w, n) == 0) return true;
        p = e;
    }
    return false;
}
inline uint64_t limit_ms(const char* script) { return has_word(script, "J") ? kJoinLimitMs : kHandoffLimitMs; }
// the press interval of a B~COND[@MS] step (dflt without @MS); 0 = not a B~ step
inline unsigned b_step_every(const std::string& s, unsigned dflt)
{
    if (s.size() <= 2 || s[1] != '~') return 0;
    const size_t at = s.find('@');
    return at == std::string::npos ? dflt : unsigned(std::strtoul(s.c_str() + at + 1, nullptr, 10));
}
// step = the running step; in_step_ms = since it began; presses = a B~ step's presses so far; press_due = its next press is due now;
// over_total = the drive's limit_ms has passed
inline Cap cap_check(const std::string& step, uint64_t in_step_ms, int presses, bool press_due, bool over_total)
{
    if (over_total) return Cap::Total;
    if (step == "J" || step == "end" || step == "home") return Cap::None;
    if (b_step_every(step, 1) && presses >= kStepCapPresses && press_due) return Cap::Presses;
    if (in_step_ms >= kStepCapMs) return Cap::Step;
    return Cap::None;
}
inline const char* cap_text(Cap c, uint64_t limit)
{
    switch (c) {
    case Cap::Step: return "no progress for 12 s at this step";
    case Cap::Presses: return "3 presses at this step and the screen it waits for did not come";
    case Cap::Total: return limit >= kJoinLimitMs ? "the 60 s limit" : "the 28 s limit";
    default: return "";
    }
}

// FIX (test15 review 3: only port 0 was held back): while a drive runs, ports 1-3 read an empty report too (a second pad, or the same DualSense
// seen twice: XInput on port 0 and raw HID on port 1, could derail the route). Never during a running rollback match.
inline bool blank_other_port(uint32_t port, bool driving, bool match_running) { return port != 0 && driving && !match_running; }

}  // namespace jnng

#endif
