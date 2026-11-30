// jsp_ghost_rec.h -- ENHANCEMENT (opt-in, off by default): the ghost CPU recorder, Phase 0 (recording only). Pure: the switch, the
// offline gate, the file name, the header and the row format; no game or runtime calls, so installer/tools/ghost_rec_test.cpp runs
// it on the host. The glue is jsp_ghost_rec.cpp (state reads, the hooks it is fed from, the file).
//
// Switch: JSP_GHOST_RECORD=1 (play_settings.txt or the environment). Unset, empty or anything not starting with '1' = off: a fresh
// install records nothing and the glue returns after one flag test.
//
// Online (opt-in on top: JSP_GHOST_RECORD_ONLINE=1, a local setting): a rollback session's CONFIRMED ticks only (NetPending below), from this PC's
// side (<...>_net.csv) and, with 2 players, the peer's side (<...>_opp.csv, tagged "opponent", never the peer's name); "# online 1" in the header.
//
// What is recorded: in an OFFLINE fight only (never while a rollback / online session runs: Gate below), one row per fight tick (the pad
// read of port 0 that feeds a game frame, 30 per second at full speed), to <run>/ghost_rec/<date>-<time>_<c0>-<c1>-<c2>-<c3>.csv:
//   # comment lines (format version, build id, stage, picks, the local slot, the column list)
//   one header line, then rows. The first 7 columns are exactly the feed CSV (JSP_ROLLBACK_INPUTS):
//   tick,buttons,lx,ly,rx,ry,connected  -- so a recording also replays as a feed (load_feed reads the first 7 and skips '#' lines).
//   then timer (fight seconds left, -1 unlimited / unknown), vg0, vg1 (the two
//   teams' Victory gauges, full = 7500), then per fighter k = 0..3 (setup slots 0..3: 0 Player 1, 1 its partner, 2 and 3 the other team):
//   fK_ok,fK_x,fK_y,fK_z,fK_yaw,fK_hp,fK_hpmax,fK_hprec,fK_st,fK_stmax,fK_act,fK_mot
//   (ok 0 = the fighter was not readable this tick: every other field of it is 0). Units: world units (x, z ground, y up); yaw degrees
//   [0, 360) from the fighter's yaw (0 = +z, 90 = +x); health in hundredths as the game keeps it; Stamina whole units; act = the action id of the state
//   the fighter is in (the .ocm action list), mot = the motion id last started on it. The field map: the ghost notes (STATE_MAP.md).
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace jgr {

inline constexpr const char* kKey = "JSP_GHOST_RECORD";
inline constexpr const char* kFeedKey = "JSP_GHOST_FEED";   // TEST: <csv> (feed format) drives Player 1 in a recorded fight (offline only)
inline constexpr int kFormat = 3;   // 2 (P2): + f0_aw..f3_aw at the end of the row, "# keyconfig"; 3: + combo, f0_dmg..f3_dmg (format 1 and 2 rows still parse)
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
    int32_t dmg = -1;  // format 3: health damage this fighter took since the last row (the apply-damage call 0x00085B84, r4, hundredths), 0 none, -1 unknown
};

struct Row {
    uint32_t tick = 0;
    Pad pad;
    int32_t timer = -1, vg[2] = { -1, -1 };
    Fighter f[kFighters];
    int32_t combo = -1;   // format 3: the combo number on screen (the largest hit count of the combo gauges 0x00879DA0 +0x3F0 while +0x3EC is up), 0 none, -1 unknown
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
    bool online = false;           // "# online 1": a rollback session's CONFIRMED ticks (NetPending), recorded from local_slot's side
    bool side_opp = false;         // "# side opponent": local_slot is the online PEER's fighter (the _opp file; a ghost built from it copies them)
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

// The online peer's player tag (review P1): always this fixed word, never anything made from the peer's online name.
inline constexpr const char* kPeerTag = "opponent";
// review P2: online recording for THIS session, from the settings' live values (JSP_GHOST_RECORD, JSP_GHOST_RECORD_ONLINE) and whether the
// recorder's hooks run in this process (installed at start-up, so an off-at-start recorder stays off until the game restarts)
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
    s += ",combo";                                                                          // format 3: after those, so format-2 readers by position still work
    for (int k = 0; k < kFighters; k++) { s += ",f"; s += std::to_string(k); s += "_dmg"; }
    return s;
}
inline constexpr int kColumns1 = 10 + kFighters * 12;           // format 1
inline constexpr int kColumns2 = kColumns1 + kFighters;         // format 2
inline constexpr int kColumns = kColumns2 + 1 + kFighters;      // format 3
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
    if (m.online) s += "# online 1\n";   // readers that do not know the key skip it ('#' line)
    if (m.side_opp) s += "# side opponent\n";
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
    if (w > 0 && (size_t)w < n) w += std::snprintf(out + w, n - w, ",%d", (int)r.combo);
    for (int k = 0; k < kFighters && w > 0 && (size_t)w < n; k++) w += std::snprintf(out + w, n - w, ",%d", (int)r.f[k].dmg);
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
    if ((int)c.size() != kColumns && (int)c.size() != kColumns2 && (int)c.size() != kColumns1) return false;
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
        if ((int)c.size() >= kColumns2) x.aw = std::strtoll(c[kColumns1 + k].c_str(), nullptr, 10);
        if ((int)c.size() == kColumns) x.dmg = s(kColumns2 + 1 + k);
    }
    if ((int)c.size() == kColumns) r->combo = s(kColumns2);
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

// ---- ONLINE recording (opt-in: JSP_GHOST_RECORD=1 AND JSP_GHOST_RECORD_ONLINE=1, both local settings, neither a debug switch) ----------------------
// A rollback session simulates ticks on predicted inputs and runs them again after a rollback, so a row read at a save may be wrong. NetPending holds the
// rows of the saves by GekkoNet frame and hands out a row only once its frame is CONFIRMED (frame < GekkoNet's final frame, the same test the KO scan and
// the page dump use): by then both PCs simulated that frame on the same inputs, and no rollback can reach it any more. A rollback drops the rows above
// its target (their re-saves put them again); a later save of a frame replaces the earlier one. The inputs of every slot come from the Advance events
// (the last delivery of a frame is the confirmed one once the frame is final). Main thread only; the writer thread gets the confirmed rows.
inline constexpr const char* kOnlineKey = "JSP_GHOST_RECORD_ONLINE";
inline bool net_gate(bool record_key, bool online_key) { return record_key && online_key; }
inline bool net_enabled(const char* record, const char* online, bool hooks_installed) { return hooks_installed && net_gate(key_on(record), key_on(online)); }

struct NetRow {
    int32_t frame = -1;    // GekkoNet frame of the save (session tick - 1)
    bool fight = false;    // the fight is on in this tick's state (the writer's Span)
    Row r;                 // the state (r.pad: filled from the inputs when confirmed)
    Pad pads[kFighters];   // every slot's confirmed input (setup slot order), connected = false: no input known
    int32_t chars[kFighters] = { -1, -1, -1, -1 };   // each fighter's character (its health object +0x28), -1 = none
    NetRow() { for (auto& p : pads) p.connected = false; }
};

class NetPending {
public:
    static constexpr size_t kMax = 600;   // 20 s of unconfirmed ticks; more (a stuck peer) drops the oldest and counts them
    void put(const NetRow& r)
    {
        if (r.frame <= emitted_) return;   // already handed out (cannot happen: a confirmed frame is never saved again)
        rows_.erase(rows_.lower_bound(r.frame), rows_.end());   // a save of frame f: anything above f is from before a rollback
        rows_[r.frame] = r;
        while (rows_.size() > kMax) { rows_.erase(rows_.begin()); lost_++; }
    }
    void input(int32_t frame, const Pad* by_slot)
    {
        if (frame <= emitted_) return;
        auto& a = pads_[frame];
        for (int k = 0; k < kFighters; k++) a[k] = by_slot[k];
        while (pads_.size() > kMax + 64) pads_.erase(pads_.begin());
    }
    void drop_after(int32_t frame) { rows_.erase(rows_.upper_bound(frame), rows_.end()); }
    // the rows of frames below final_frame, oldest first, each with its frame's inputs (pad_shift: inputs of frame + pad_shift)
    void take(int32_t final_frame, std::vector<NetRow>* out, int local_slot, int pad_shift = 0)
    {
        while (!rows_.empty() && rows_.begin()->first < final_frame) {
            NetRow r = rows_.begin()->second;
            rows_.erase(rows_.begin());
            const auto it = pads_.find(r.frame + pad_shift);
            if (it != pads_.end()) for (int k = 0; k < kFighters; k++) r.pads[k] = it->second[k];
            if (local_slot >= 0 && local_slot < kFighters) r.r.pad = r.pads[local_slot];
            emitted_ = r.frame;
            out->push_back(r);
        }
        pads_.erase(pads_.begin(), pads_.lower_bound(emitted_ + pad_shift - 1));
    }
    void reset() { rows_.clear(); pads_.clear(); emitted_ = -1; lost_ = 0; }
    size_t pending() const { return rows_.size(); }
    int32_t emitted() const { return emitted_; }
    uint64_t lost() const { return lost_; }
private:
    std::map<int32_t, NetRow> rows_;
    std::map<int32_t, std::array<Pad, kFighters>> pads_;
    int32_t emitted_ = -1;
    uint64_t lost_ = 0;
};

// GekkoNet slot p (= battle slot p = battle unit p, ASSUMPTION from jsp_net_native_fight.h "record i = battle slot i = GekkoNet slot i") -> setup slot
// (the recorder's fighter order): unit 0 -> 0, 1 -> 2, 2 -> 1, 3 -> 3.
inline int slot_of_unit(uint32_t u) { return u == 0 ? 0 : u == 1 ? 2 : u == 2 ? 1 : u == 3 ? 3 : -1; }

}  // namespace jgr
