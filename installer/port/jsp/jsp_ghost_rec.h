// jsp_ghost_rec.h -- ENHANCEMENT (opt-in, off by default): the ghost CPU recorder, Phase 0 (recording only). Pure: the switch, the
// offline gate, the file name, the header and the row format; no game or runtime calls, so installer/tools/ghost_rec_test.cpp runs
// it on the host. The glue is jsp_ghost_rec.cpp (state reads, the hooks it is fed from, the file).
//
// Switch: JSP_GHOST_RECORD=1 (play_settings.txt or the environment). Unset, empty or anything not starting with '1' = off: a fresh
// install records nothing and the glue returns after one flag test.
//
// What is recorded: in an OFFLINE fight only (never while a rollback / online session runs: Gate below), one row per fight tick (the pad
// read of port 0 that feeds a game frame, 30 per second at full speed), to <run>/ghost_rec/<date>-<time>_<c0>-<c1>-<c2>-<c3>.csv:
//   # comment lines (format version, build id, stage, picks, the local slot, the column list)
//   one header line, then rows. The first 7 columns are exactly the feed CSV (D:\jsp-own\feeds, JSP_ROLLBACK_INPUTS):
//   tick,buttons,lx,ly,rx,ry,connected  -- so a recording also replays as a feed (load_feed reads the first 7 and skips '#' lines).
//   then timer (fight seconds left, -1 unlimited / unknown), vg0, vg1 (the two
//   teams' Victory gauges, full = 7500), then per fighter k = 0..3 (setup slots 0..3: 0 Player 1, 1 its partner, 2 and 3 the other team):
//   fK_ok,fK_x,fK_y,fK_z,fK_yaw,fK_hp,fK_hpmax,fK_hprec,fK_st,fK_stmax,fK_act,fK_mot
//   (ok 0 = the fighter was not readable this tick: every other field of it is 0). Units: world units (x, z ground, y up); yaw degrees
//   [0, 360) from the fighter's yaw (0 = +z, 90 = +x); health in hundredths as the game keeps it; Stamina whole units; act = the action id of the state
//   the fighter is in (the .ocm action list), mot = the motion id last started on it. The field map: D:\jsp-audit\ghost\STATE_MAP.md.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace jgr {

inline constexpr const char* kKey = "JSP_GHOST_RECORD";
inline constexpr const char* kFeedKey = "JSP_GHOST_FEED";   // TEST: <csv> (feed format) drives Player 1 in a recorded fight (offline only)
inline constexpr int kFormat = 2;   // 2 (P2): + f0_aw..f3_aw at the end of the row, "# keyconfig" (format 1 rows still parse)
inline constexpr int kFighters = 4;
inline constexpr unsigned kMinFreeMB = 200;   // no new recording with less free space on its drive (review G3)

// Writes that remember a failure (review G3: a full disk must not leave a cut-off file that the log calls complete). *err stays set.
inline bool put(FILE* f, const void* d, size_t n, bool* err) { if (!f || std::fwrite(d, 1, n, f) != n) *err = true; return !*err; }
inline void flush(FILE* f, bool* err) { if (!f || std::fflush(f) != 0 || std::ferror(f)) *err = true; }

// Off unless the value starts with '1' (a stray "0", "off" or empty line stays off).
inline bool key_on(const char* v) { return v && v[0] == '1'; }

// The offline gate, asked on every tick. session: a rollback run / running session / re-run tick (jsp_session_on); online_mode: the
// battle mode object is the ONLINE one (vtable 0x00878A70, Friendly / Rank Match); offline_mode: a battle mode object exists and is
// not the online one (Free Battle's is 0x008794A8, seen in run explore2; 0x008789D0 is another offline mode). Records only then.
inline bool gate(bool key, bool session, bool online_mode, bool offline_mode) { return key && !session && !online_mode && offline_mode; }

struct Pad { uint16_t buttons = 0; uint8_t lx = 128, ly = 128, rx = 128, ry = 128; bool connected = true; };

struct Fighter {
    bool ok = false;
    float x = 0, y = 0, z = 0, yaw = 0;
    int32_t hp = 0, hp_max = 0, hp_rec = 0, st = 0, st_max = 0;
    int32_t act = -1, mot = -1;
    int64_t aw = -1;   // format 2: the fighter's mapped action word (its input block +0x18 = pad +0x204, under its mask), -1 unknown
};

struct Row {
    uint32_t tick = 0;
    Pad pad;
    int32_t timer = -1, vg[2] = { -1, -1 };
    Fighter f[kFighters];
};

struct Meta {
    std::string build;             // the build id (8 hex digits)
    std::string date;              // YYYYMMDD-HHMMSS (local time of the fight start)
    int stage = -1;                // stage select +0x6C (the game's stage id)
    int chars[kFighters] = { -1, -1, -1, -1 };   // setup slot +0x0C, -1 = slot not in the fight
    int ctl[kFighters] = { -1, -1, -1, -1 };     // setup slot +0x00 (2 = CPU)
    int team[kFighters] = { -1, -1, -1, -1 };    // setup slot +0x10
    int local_slot = 0;            // the slot whose pad is recorded (Player 1)
    int time_limit = -1;           // seconds, 0 = unlimited, -1 unknown
    std::string names[kFighters];  // format 2: the player tag of a pad-driven slot (JSP_GHOST_NAME_P1 / _P2, clean_name), "" = none
};

// A player tag (JSP_GHOST_NAME_P1 / _P2, a local presentation setting): A-Z a-z 0-9 _ - only (spaces become _), at most 31 characters.
// The ghost builder groups recordings by tag and character, so a friend's ghost grows from every match they play on that pad.
inline std::string clean_name(const char* v)
{
    std::string s;
    for (const char* p = v; p && *p && s.size() < 31; p++) {
        const char c = *p;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-') s += c;
        else if (c == ' ') s += '_';
    }
    return s;
}

// <date>_<c0>-<c1>-<c2>-<c3>.csv, a missing slot as "x"; only digits, '-', '_' and 'x' (safe on every file system).
inline std::string file_name(const Meta& m)
{
    std::string s;
    for (char c : m.date) if ((c >= '0' && c <= '9') || c == '-') s += c;
    if (s.empty()) s = "nodate";
    s += '_';
    for (int k = 0; k < kFighters; k++) {
        if (k) s += '-';
        if (m.chars[k] >= 0 && m.chars[k] < 1000) s += std::to_string(m.chars[k]); else s += 'x';
    }
    return s + ".csv";
}

inline std::string columns()
{
    std::string s = "tick,buttons,lx,ly,rx,ry,connected,timer,vg0,vg1";
    static const char* f[] = { "ok", "x", "y", "z", "yaw", "hp", "hpmax", "hprec", "st", "stmax", "act", "mot" };
    for (int k = 0; k < kFighters; k++)
        for (const char* n : f) { s += ",f"; s += std::to_string(k); s += '_'; s += n; }
    for (int k = 0; k < kFighters; k++) { s += ",f"; s += std::to_string(k); s += "_aw"; }   // format 2: at the end, so format-1 readers by position still work
    return s;
}
inline constexpr int kColumns1 = 10 + kFighters * 12;           // format 1
inline constexpr int kColumns = kColumns1 + kFighters;          // format 2
// "# keyconfig <29 hex words>": the recorded player's key table (input block +0x2F4; the default is jgh::kKeyTable), once per fight
inline std::string keyconfig_line(const uint32_t* t, int n)
{
    std::string s = "# keyconfig";
    char b[16];
    for (int i = 0; i < n; i++) { std::snprintf(b, sizeof b, " %X", t[i]); s += b; }
    return s + "\n";
}

inline std::string header(const Meta& m)
{
    char b[512];
    std::string s;
    std::snprintf(b, sizeof b, "# jsp ghost recording, format %d\n# build %s\n# date %s\n# stage %d\n# time_limit %d\n# local_slot %d\n",
                  kFormat, m.build.c_str(), m.date.c_str(), m.stage, m.time_limit, m.local_slot);
    s += b;
    s += "# slots char/ctl/team:";
    for (int k = 0; k < kFighters; k++) { std::snprintf(b, sizeof b, " %d/%d/%d", m.chars[k], m.ctl[k], m.team[k]); s += b; }
    s += "\n";
    for (int k = 0; k < kFighters; k++) if (!m.names[k].empty()) s += "# player " + std::to_string(k) + " " + m.names[k] + "\n";   // format 2
    s += columns() + "\n";
    return s;
}

// Floats with 3 decimals (a thousandth of a world unit), yaw with 1: enough for a situation key and short rows.
inline int format_row(const Row& r, char* out, size_t n)
{
    int w = std::snprintf(out, n, "%u,%u,%u,%u,%u,%u,%u,%d,%d,%d", r.tick, (unsigned)r.pad.buttons, (unsigned)r.pad.lx, (unsigned)r.pad.ly,
                          (unsigned)r.pad.rx, (unsigned)r.pad.ry, r.pad.connected ? 1u : 0u, (int)r.timer, (int)r.vg[0], (int)r.vg[1]);
    for (int k = 0; k < kFighters && w > 0 && (size_t)w < n; k++) {
        const Fighter& f = r.f[k];
        if (!f.ok) { w += std::snprintf(out + w, n - w, ",0,0,0,0,0,0,0,0,0,0,-1,-1"); continue; }
        w += std::snprintf(out + w, n - w, ",1,%.3f,%.3f,%.3f,%.1f,%d,%d,%d,%d,%d,%d,%d", f.x, f.y, f.z, f.yaw, (int)f.hp, (int)f.hp_max,
                           (int)f.hp_rec, (int)f.st, (int)f.st_max, (int)f.act, (int)f.mot);
    }
    for (int k = 0; k < kFighters && w > 0 && (size_t)w < n; k++) w += std::snprintf(out + w, n - w, ",%lld", (long long)r.f[k].aw);
    if (w <= 0 || (size_t)w + 1 >= n) return -1;
    out[w++] = '\n'; out[w] = 0;
    return w;
}

// The inverse (Phase 1 tools and the host test): false for a short or malformed line, a '#' line or the header.
inline bool parse_row(const char* line, Row* r)
{
    if (!line || line[0] < '0' || line[0] > '9') return false;
    std::vector<std::string> c;
    std::string cur;
    for (const char* p = line; ; p++) {
        if (*p == ',' || !*p || *p == '\n' || *p == '\r') { c.push_back(cur); cur.clear(); if (*p != ',') break; }
        else cur += *p;
    }
    if ((int)c.size() != kColumns && (int)c.size() != kColumns1) return false;
    auto u = [&](int i) { return std::strtoul(c[i].c_str(), nullptr, 10); };
    auto s = [&](int i) { return (int32_t)std::strtol(c[i].c_str(), nullptr, 10); };
    auto f = [&](int i) { return std::strtof(c[i].c_str(), nullptr); };
    *r = Row();
    r->tick = (uint32_t)u(0);
    r->pad.buttons = (uint16_t)u(1); r->pad.lx = (uint8_t)u(2); r->pad.ly = (uint8_t)u(3); r->pad.rx = (uint8_t)u(4); r->pad.ry = (uint8_t)u(5);
    r->pad.connected = u(6) != 0;
    r->timer = s(7); r->vg[0] = s(8); r->vg[1] = s(9);
    for (int k = 0; k < kFighters; k++) {
        const int b = 10 + k * 12;
        Fighter& x = r->f[k];
        x.ok = u(b) != 0;
        x.x = f(b + 1); x.y = f(b + 2); x.z = f(b + 3); x.yaw = f(b + 4);
        x.hp = s(b + 5); x.hp_max = s(b + 6); x.hp_rec = s(b + 7); x.st = s(b + 8); x.st_max = s(b + 9); x.act = s(b + 10); x.mot = s(b + 11);
        if ((int)c.size() == kColumns) x.aw = std::strtoll(c[kColumns1 + k].c_str(), nullptr, 10);
    }
    return true;
}

// yaw in degrees [0, 360) of a look row (lx, lz) on the ground plane; 0 = +z, 90 = +x. (0, 0) gives 0.
inline float yaw_deg(float lx, float lz)
{
    if (lx == 0.0f && lz == 0.0f) return 0.0f;
    const double d = std::atan2((double)lx, (double)lz) * 57.29577951308232;
    const float y = (float)(d < 0 ? d + 360.0 : d);
    return y >= 360.0f ? 0.0f : y;   // a tiny negative angle rounds up to 360.0f as a float
}

// yaw in degrees [0, 360) from the game's yaw in radians (-pi..pi, 0 = +z, pi/2 = +x: the fighter's owner object +0x164).
inline float yaw_from_rad(float r)
{
    if (!(r == r) || r > 1000.0f || r < -1000.0f) return 0.0f;   // NaN or garbage
    double d = std::fmod((double)r * 57.29577951308232, 360.0);
    if (d < 0) d += 360.0;
    const float y = (float)d;
    return y >= 360.0f ? 0.0f : y;
}

// The fight boundaries the glue keeps: a recording opens on the first tick with the fight on and the players free to move, and closes
// when the fight has been off for `close_after` ticks in a row (the HUD flickers off for a frame on some cuts). Pure counter.
class Span {
public:
    explicit Span(uint32_t close_after = 45) : close_after_(close_after) {}
    enum class Ev : uint8_t { None, Open, Close };
    Ev step(bool fight_on)
    {
        if (fight_on) { off_ = 0; if (!open_) { open_ = true; return Ev::Open; } return Ev::None; }
        if (!open_) return Ev::None;
        if (++off_ >= close_after_) { open_ = false; off_ = 0; return Ev::Close; }
        return Ev::None;
    }
    bool open() const { return open_; }
    void reset() { open_ = false; off_ = 0; }
private:
    uint32_t close_after_, off_ = 0;
    bool open_ = false;
};

}  // namespace jgr
