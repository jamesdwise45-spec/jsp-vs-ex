// jsp_safemode.h -- ENHANCEMENT (display only, graphics lane 2; the owner 2026-11-29: "Auto + safe mode"): when the resolution was picked
// automatically for this PC (RES_SCALE_AUTO=1 beside RES_SCALE in the settings file: firstrun.py display_defaults or the settings
// window's AutoRes) and a fight shows under 27 frames per second for 10 seconds in a row, the next start uses one step lower
// (3 -> 2 -> 1) and the main menu shows a short note. A resolution the player chose (no RES_SCALE_AUTO line; every choice in the
// settings windows or in Options > Port Settings drops that line) is never changed.
// Display only: the watcher reads the flip count and the fight-HUD clock and writes the settings file once; it never writes guest
// memory, so the fight (and its rollback hash) is the same with it on or off. The running game keeps its resolution (the swap chain
// and targets are built once, at the first present); the lower one applies from the next start.
// Header only, no OS or game calls: installer/tools/safemode_test.cpp runs it on the host. Glue: jsp_port_menu.cpp (pad tick, notice).
#pragma once
#include <cstdint>
#include <cstdlib>
#include <string>
#include "jsp_settings.h"

namespace jpsm {

inline constexpr double kFpsFloor = 27.0;     // a second under this counts as low
inline constexpr int kLowSeconds = 10;        // this many low seconds in a row trigger the step
inline constexpr uint64_t kGraceMs = 5000;    // the first seconds of each fight do not count (first shader builds, intros)
inline constexpr const char* kKeyAuto = "RES_SCALE_AUTO";        // "1": RES_SCALE was picked for this PC, not by the player
inline constexpr const char* kKeyFrom = "RES_SCALE_SAFE_FROM";   // the value safe mode stepped down from (for the notes)

// The next lower step of an automatic resolution: 3 -> 2, 2 -> 1, anything in between -> the whole number under it; "" = none.
inline std::string step_down(const std::string& cur)
{
    char* e = nullptr;
    const double v = std::strtod(cur.c_str(), &e);
    if (cur.empty() || !e || *e || !(v > 1.0)) return "";
    const int lower = (v == (double)(int)v) ? (int)v - 1 : (int)v;
    return lower >= 1 ? std::to_string(lower > 4 ? 4 : lower) : "";
}

// Armed: the start's own environment (the launcher turned the file's lines into it) says the scale is automatic and can go down.
inline bool armed(const char* auto_env, const char* scale_env)
{
    return auto_env && std::string(auto_env) == "1" && scale_env && !step_down(scale_env).empty();
}

// Counts fight seconds under kFpsFloor. feed() is called often (every pad read); flips = the game's flip requests so far,
// in_fight = the fight HUD is up. Returns true once, on the call that completes the kLowSeconds-th low second in a row.
struct Watch {
    uint64_t win_ms = 0;        // start of the current one-second window (0 = none yet)
    uint32_t win_flips = 0;
    bool win_fight = false;     // every call of this window was in a counted part of a fight
    uint64_t fight_since = 0;   // when the fight HUD came up (0 = not up)
    int low_run = 0;
    bool fired = false;
    double last_fps = 0;

    bool feed(uint64_t now_ms, uint32_t flips, bool in_fight)
    {
        if (fired) return false;
        if (!in_fight) fight_since = 0; else if (!fight_since) fight_since = now_ms;
        const bool counted = in_fight && now_ms - fight_since >= kGraceMs;
        if (!win_ms) { win_ms = now_ms; win_flips = flips; win_fight = counted; return false; }
        win_fight = win_fight && counted;
        const uint64_t dt = now_ms - win_ms;
        if (dt < 1000) return false;
        last_fps = (double)(uint32_t)(flips - win_flips) * 1000.0 / (double)dt;
        if (!win_fight) low_run = 0;
        else if (last_fps < kFpsFloor) low_run++;
        else low_run = 0;
        win_ms = now_ms; win_flips = flips; win_fight = counted;
        if (low_run >= kLowSeconds) { fired = true; return true; }
        return false;
    }
};

// The settings file text with the step applied: only when it still holds RES_SCALE=cur and RES_SCALE_AUTO=1 (the player did not
// choose meanwhile). RES_SCALE becomes next, RES_SCALE_AUTO stays (a later fight may step again), RES_SCALE_SAFE_FROM=cur is set.
// false = left alone (why says it).
inline bool apply(std::string& text, const std::string& cur, const std::string& next, std::string& why)
{
    jps::File f = jps::File::parse(text);
    std::string v, a;
    if (!f.get("RES_SCALE", v) || v != cur) { why = "the file's RES_SCALE is not " + cur + " any more"; return false; }
    if (!f.get(kKeyAuto, a) || a != "1") { why = "the player chose the resolution (no RES_SCALE_AUTO=1)"; return false; }
    if (next.empty()) { why = "already at the lowest step"; return false; }
    f.set("RES_SCALE", next);
    f.set(kKeyFrom, cur);
    text = f.text();
    return true;
}

inline const char* level_name(const std::string& v)
{
    return v == "1" ? "720p" : v == "2" ? "1440p" : v == "3" ? "4K" : v == "4" ? "5K" : "a lower resolution";
}

// The main menu note (two lines, the same place as the online notices).
inline void notice(const std::string& from, const std::string& to, std::string& l1, std::string& l2)
{
    l1 = std::string("Safe mode: the game ran under 27 FPS for 10 seconds.");
    l2 = std::string("Next start: ") + level_name(to) + " (was " + level_name(from) + "). Options > Port Settings changes it.";
}

}  // namespace jpsm
