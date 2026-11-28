// jsp_online_rooms.h -- ENHANCEMENT (online menus, layout B data, not wired to a menu yet): the room list model of the Rooms page and the hub's
// "Rooms open" / "updated N s ago" / Newest peek, plus the ping-before-join helpers. Header only, no OS calls, no game memory, no sockets:
// installer/tools/online_rooms_test.cpp runs it on the host. Inventory and design: D:\jsp-audit\ui\DATA-BACKENDS.md (kept outside the repo).
//
// Source of the data: re-psn's ROOM_LIST (docs/api.md "Rooms", v0.8.0), the answer to SEARCH_ROOMS start u16 | max u16. The server lists the
// rooms of the caller's communication id that are not full and not invite-only, oldest first; there is no filter, no room name and no ping in it.
// Per room: room_id u64 | owner online_id[16] | cur u8 | max u8 | flags u32 | external blob. For the game's own Friendly Match rooms the external
// blob is the toolkit's Matching2 attribute pack (sceNpMatching2.c attrs_pack: id u16 | kind u8 | int u32, or bin u16 len + bytes), and the flags
// are the game's SDK flagAttr. Nothing here sends a request: the caller feeds it the bytes of a ROOM_LIST (from a future toolkit export over the
// game's own np_psnr connection, or from a port psnr client), and draws what it returns.
//
// What a room's mode means (the game, jsp_net_native.cpp versus notes): every Friendly Match room has 4 places and every fight is 2 vs 2 fighters,
// the empty places are COM. "1 vs 1" is a room of 2 humans (each with a COM partner), "2 vs 2" one of 3-4 humans. 3 vs 3 is offline Free Battle only
// (feat_3v3.cpp; six_live() is forced off while a rollback match runs): no 3 vs 3 room exists online today, so a 3v3 room can only come from a future
// port advert and is always labelled "no rollback" here (3v3 rollback is not enabled, and the rollback mesh is capped at 4 PCs, jsp_net_four.h).
// Without an advert the mode comes from the room's places: 2 -> 1v1, 3..4 -> 2v2, 5..6 -> 3v3 (the game's own rooms read as 2v2, 4 places).
//
// The advert (design, NOT produced by any build yet): one extra bin attribute kAdvertAttr appended LAST to the external pack of a room the port
// creates, holding make_advert's text. Producing it needs a toolkit change (patch 7942 in the design, not written); an older build's attrs_unpack
// reads at most 16 attributes and finds attributes by id, so an appended unknown id is ignored by every build. SDK titles use ids 0x004C..0x0059 only.
#ifndef JSP_ONLINE_ROOMS_H
#define JSP_ONLINE_ROOMS_H

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace jor {

// ---- shared small helpers (also used by jsp_online_recent.h and jsp_online_code.h) ----
inline uint32_t fnv1a(const std::string& s)
{
    uint32_t h = 2166136261u;
    for (char ch : s) { h ^= (uint8_t)ch; h *= 16777619u; }
    return h;
}
inline std::string lower(std::string s)
{
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}
// The re-psn server as the player typed it (repsn.ini server=host[:port]), normalised so "Host", "host" and "host:36100" are one server.
inline std::string server_norm(const std::string& s)
{
    std::string v = lower(s);
    while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
    size_t a = 0; while (a < v.size() && (v[a] == ' ' || v[a] == '\t')) a++;
    v = v.substr(a);
    if (v.size() > 6 && v.compare(v.size() - 6, 6, ":36100") == 0 && std::count(v.begin(), v.end(), ':') == 1) v.resize(v.size() - 6);
    return v;
}

// ---- modes and tabs ----
enum class Mode { Unknown = 0, M1v1 = 1, M2v2 = 2, M3v3 = 3 };
inline int places(Mode m) { return m == Mode::M1v1 ? 2 : m == Mode::M2v2 ? 4 : m == Mode::M3v3 ? 6 : 0; }
inline const char* mode_text(Mode m) { return m == Mode::M1v1 ? "1 vs 1" : m == Mode::M2v2 ? "2 vs 2" : m == Mode::M3v3 ? "3 vs 3" : "?"; }
inline const char* mode_key(Mode m) { return m == Mode::M1v1 ? "1v1" : m == Mode::M2v2 ? "2v2" : m == Mode::M3v3 ? "3v3" : "?"; }
inline Mode mode_from_key(const std::string& k) { return k == "1v1" ? Mode::M1v1 : k == "2v2" ? Mode::M2v2 : k == "3v3" ? Mode::M3v3 : Mode::Unknown; }
// a room's places without an advert: 2 -> 1v1, 3..4 -> 2v2, 5..6 -> 3v3
inline Mode mode_from_places(int max) { return max == 2 ? Mode::M1v1 : max >= 3 && max <= 4 ? Mode::M2v2 : max >= 5 && max <= 6 ? Mode::M3v3 : Mode::Unknown; }

enum class Tab { All = 0, T1v1 = 1, T2v2 = 2, T3v3 = 3 };
constexpr int kTabs = 4;
inline const char* tab_text(Tab t) { return t == Tab::T1v1 ? "1 vs 1" : t == Tab::T2v2 ? "2 vs 2" : t == Tab::T3v3 ? "3 vs 3" : "All rooms"; }
inline bool in_tab(Mode m, Tab t) { return t == Tab::All || (int)m == (int)t; }

// ---- netcode per room (honest label; nothing here turns anything on) ----
// players: the humans the fight would have; max_players_setting: this PC's JSP_ROLLBACK_MAX_PLAYERS (jsp4::max_players: 2..4).
struct Netcode { bool rollback = false; const char* text = ""; };
inline Netcode netcode_for(Mode m, int players, int max_players_setting)
{
    if (m == Mode::M3v3) return { false, "No rollback: 3 vs 3 is offline only" };
    if (m == Mode::Unknown) return { false, "Unknown room type" };
    if (players <= 2) return { true, "Rollback" };
    if (players <= max_players_setting) return { true, "Rollback (3-4 players: every PC needs JSP_ROLLBACK_MAX_PLAYERS 4)" };
    return { false, "The game's own netcode (3-4 players; rollback needs JSP_ROLLBACK_MAX_PLAYERS 4 on every PC)" };
}

// ---- the wire: ROOM_LIST and the Matching2 attribute pack ----
struct WireRoom { uint64_t id = 0; std::string owner; int cur = 0, max = 0; uint32_t flags = 0; std::string external; };
struct WirePage { int total = 0; std::vector<WireRoom> rooms; };
namespace detail {
inline uint16_t be16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
inline uint32_t be32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
inline uint64_t be64(const uint8_t* p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
}  // namespace detail
// The ROOM_LIST payload as psnr_msg.data holds it (without the request id): total u16 | count u16 | count x entry. false = malformed
// (short, an entry past the end, or bytes left over); *out is then cleared.
inline bool parse_room_list(const uint8_t* d, size_t n, WirePage* out)
{
    out->total = 0; out->rooms.clear();
    if (!d || n < 4) return false;
    const int total = detail::be16(d), count = detail::be16(d + 2);
    size_t p = 4;
    std::vector<WireRoom> v;
    for (int i = 0; i < count; i++) {
        if (p + 32 > n) return false;
        WireRoom r;
        r.id = detail::be64(d + p);
        for (size_t k = 0; k < 16 && d[p + 8 + k]; k++) { const char c = (char)d[p + 8 + k]; r.owner += (c >= 0x20 && c < 0x7F) ? c : '?'; }
        r.cur = d[p + 24]; r.max = d[p + 25]; r.flags = detail::be32(d + p + 26);
        const size_t l = detail::be16(d + p + 30);
        if (p + 32 + l > n) return false;
        r.external.assign((const char*)d + p + 32, l);
        p += 32 + l;
        v.push_back(r);
    }
    if (p != n) return false;
    out->total = total; out->rooms.swap(v);
    return true;
}
struct Attr { uint16_t id = 0; uint8_t kind = 0; uint32_t num = 0; std::string bin; };
// The toolkit's attribute pack (every attribute, no cap: the toolkit's own reader stops at 16). A truncated tail is dropped.
inline std::vector<Attr> parse_attrs(const std::string& blob)
{
    std::vector<Attr> v;
    const uint8_t* p = (const uint8_t*)blob.data();
    size_t i = 0;
    while (i + 3 <= blob.size()) {
        Attr a; a.id = detail::be16(p + i); a.kind = p[i + 2]; i += 3;
        if (a.kind == 0) { if (i + 4 > blob.size()) break; a.num = detail::be32(p + i); i += 4; }
        else { if (i + 2 > blob.size()) break; const size_t l = detail::be16(p + i); i += 2; if (i + l > blob.size()) break; a.bin.assign((const char*)p + i, l); i += l; }
        v.push_back(a);
    }
    return v;
}

// ---- the port advert (design: see the top of the file) ----
constexpr uint16_t kAdvertAttr = 0x4A53;   // 'J' 'S': outside the SDK's 0x004C..0x0059
constexpr size_t kNameMax = 24;
struct Advert { bool ok = false; uint32_t build = 0; Mode mode = Mode::Unknown; bool rollback = false; bool locked = false; int host_rtt_ms = -1; std::string name; };
// a room name: printable ASCII without ';' '=' '|', spaces trimmed, at most kNameMax
inline std::string clean_name(const std::string& s)
{
    std::string o;
    for (char c : s) if (c >= 0x20 && c < 0x7F && c != ';' && c != '=' && c != '|') o += c;
    while (!o.empty() && o.back() == ' ') o.pop_back();
    size_t a = 0; while (a < o.size() && o[a] == ' ') a++;
    o = o.substr(a);
    if (o.size() > kNameMax) o.resize(kNameMax);
    return o;
}
// "jsr=1;ver=xxxxxxxx;mode=2v2;rb=1;lock=0;rtt=45;name=..." (rtt: the host's own round trip to the server, ms; omitted when unknown)
inline std::string make_advert(const Advert& a)
{
    char b[96];
    std::snprintf(b, sizeof b, "jsr=1;ver=%08x;mode=%s;rb=%d;lock=%d", (unsigned)a.build, mode_key(a.mode), a.rollback ? 1 : 0, a.locked ? 1 : 0);
    std::string s = b;
    if (a.host_rtt_ms >= 0 && a.host_rtt_ms <= 60000) s += ";rtt=" + std::to_string(a.host_rtt_ms);
    const std::string n = clean_name(a.name);
    if (!n.empty()) s += ";name=" + n;
    return s;
}
// Lenient on order and unknown keys (a later build may add some); strict on "jsr=1" first, a valid ver and a known mode.
inline Advert parse_advert(const std::string& s)
{
    Advert a;
    if (s.compare(0, 6, "jsr=1;") != 0 && s != "jsr=1") return a;
    bool have_ver = false;
    size_t i = 0;
    while (i < s.size()) {
        size_t e = s.find(';', i); if (e == std::string::npos) e = s.size();
        const std::string kv = s.substr(i, e - i); i = e + 1;
        const size_t q = kv.find('='); if (q == std::string::npos) continue;
        const std::string k = kv.substr(0, q), v = kv.substr(q + 1);
        if (k == "ver") {
            if (v.size() != 8 || v.find_first_not_of("0123456789abcdef") != std::string::npos) return Advert();
            a.build = (uint32_t)std::strtoul(v.c_str(), nullptr, 16); have_ver = true;
        }
        else if (k == "mode") a.mode = mode_from_key(v);
        else if (k == "rb") a.rollback = v == "1";
        else if (k == "lock") a.locked = v == "1";
        else if (k == "rtt") { if (!v.empty() && v.size() <= 5 && v.find_first_not_of("0123456789") == std::string::npos) { const int r = std::atoi(v.c_str()); a.host_rtt_ms = r <= 60000 ? r : -1; } }
        else if (k == "name") a.name = clean_name(v);
    }
    a.ok = have_ver && a.mode != Mode::Unknown;
    return a;
}
// The external pack of a room: its advert, if any
inline Advert advert_of(const std::string& external)
{
    for (const Attr& x : parse_attrs(external)) if (x.id == kAdvertAttr && x.kind == 1) return parse_advert(x.bin);
    return Advert();
}
// A port rollback rendezvous room (jsp_net_repsn.h: flag bit 30 and "rb=1;ver=..."): not a room a player joins from the list.
inline bool is_rendezvous(const WireRoom& r) { return (r.flags & 0x40000000u) && r.external.compare(0, 9, "rb=1;ver=") == 0; }

// ---- one room as the page shows it ----
enum class Ver { Unknown = 0, Match = 1, Other = 2 };
struct Context { uint32_t own_build = 0; int max_players_setting = 2; };
struct RoomEntry {
    uint64_t id = 0;
    std::string host;          // the owner's online name (ROOM_LIST)
    std::string name;          // the advert's room name, "" without one (display_name)
    int members = 0, max = 0;
    uint32_t flags = 0;
    Mode mode = Mode::Unknown; bool mode_from_advert = false;
    bool locked = false;       // advert only: invite-only rooms are never listed by re-psn
    Ver ver = Ver::Unknown; uint32_t build = 0;
    bool rollback = false; const char* netcode = "";   // for the fight this PC would join (members + 1 humans)
    int host_rtt_ms = -1;      // advert only
    std::string display_name() const { return !name.empty() ? name : host.empty() ? std::string("Open room") : host + "'s room"; }
    std::string players_text() const { return std::to_string(members) + "/" + std::to_string(max); }
};
inline RoomEntry make_entry(const WireRoom& w, const Context& c)
{
    RoomEntry e;
    e.id = w.id; e.host = w.owner; e.members = w.cur; e.max = w.max; e.flags = w.flags;
    const Advert a = advert_of(w.external);
    if (a.ok) {
        e.mode = a.mode; e.mode_from_advert = true; e.name = a.name; e.locked = a.locked; e.host_rtt_ms = a.host_rtt_ms;
        e.build = a.build; e.ver = a.build == c.own_build ? Ver::Match : Ver::Other;
    }
    else e.mode = mode_from_places(w.max);
    const int joiners = std::min(e.members + 1, e.max > 0 ? e.max : e.members + 1);
    const Netcode n = netcode_for(e.mode, joiners, c.max_players_setting);
    if (e.ver == Ver::Other) { e.rollback = false; e.netcode = "Another version: the game's own netcode"; }
    else if (a.ok && !a.rollback && n.rollback) { e.rollback = false; e.netcode = "The game's own netcode (the host's choice)"; }
    else { e.rollback = n.rollback; e.netcode = n.text; }
    return e;
}

// ---- ping before join (see DATA-BACKENDS.md: nothing measures the host before joining today) ----
// An estimate from the two round trips to the server (the relay path's length): an upper bound of a direct path, shown with "~". -1 = unknown.
inline int estimate_ping_ms(int my_server_rtt, int host_server_rtt)
{
    if (my_server_rtt < 0 || host_server_rtt < 0) return -1;
    return std::min(my_server_rtt + host_server_rtt, 9999);
}
// round 1's 5 steps: < 40, < 80, < 120, < 180, more; 0 = unknown
inline int signal_bars(int ms) { return ms < 0 ? 0 : ms < 40 ? 5 : ms < 80 ? 4 : ms < 120 ? 3 : ms < 180 ? 2 : 1; }
inline const char* ping_verdict(int ms)
{
    return ms < 0 ? "Ping shows after you join" : ms < 80 ? "Good for rollback" : ms < 150 ? "Playable" : ms < 250 ? "Laggy" : "Too far for a smooth fight";
}
inline std::string ping_text(int ms, bool estimate) { return ms < 0 ? std::string("-- ms") : (estimate ? "~" : "") + std::to_string(ms) + " ms"; }

// ---- the list: query pacing, pages, sort, tabs, staleness ----
class RoomList {
public:
    static constexpr uint64_t kMinQueryMs = 2000;    // never more often (the server closes a connection over 200 requests/s; the rollback joiner uses 2 s too)
    static constexpr uint64_t kAutoRefreshMs = 5000; // while the page is open (re-psn's status page refreshes every 5 s)
    static constexpr uint64_t kStaleMs = 15000;      // older than this: the page says so
    static constexpr int kMaxRooms = 100;            // the toolkit's own search asks for the first 100 too
    static constexpr int kPageMax = 100;             // the max of one SEARCH_ROOMS

    explicit RoomList(const Context& c = Context()) : c_(c) {}
    void set_context(const Context& c) { c_ = c; }
    // Send a SEARCH_ROOMS now? (none in flight, the last one at least kMinQueryMs ago, the list older than kAutoRefreshMs or forced)
    // A refresh that is still paging asks for its next page at once.
    bool query_due(uint64_t now, bool force = false) const
    {
        if (in_flight_) return false;
        if (partial_) return true;
        if (asked_ && now - asked_at_ < kMinQueryMs) return false;
        return force || !updated_ || now - updated_at_ >= kAutoRefreshMs;
    }
    // The start of the next SEARCH_ROOMS: 0 for a new refresh, the rooms seen so far for the next page of a refresh whose list was cut (count < total)
    int next_start() const { return partial_ ? seen_ : 0; }
    void requested(uint64_t now) { in_flight_ = true; asked_ = true; asked_at_ = now; }
    // One ROOM_LIST answer for SEARCH_ROOMS(start): start 0 replaces the list, a later start adds its rooms (by id, once).
    void apply(const WirePage& p, int start, uint64_t now)
    {
        in_flight_ = false; error_.clear();
        if (start == 0) { pending_.clear(); seen_ = 0; skipped_ = 0; }
        total_ = p.total;
        for (const WireRoom& w : p.rooms) {
            seen_++;
            if (is_rendezvous(w)) { skipped_++; continue; }
            if (w.cur >= w.max) continue;   // the server lists open rooms only; a racing join may fill one
            if (std::any_of(pending_.begin(), pending_.end(), [&](const RoomEntry& e) { return e.id == w.id; })) continue;
            if ((int)pending_.size() < kMaxRooms) pending_.push_back(make_entry(w, c_));
        }
        partial_ = (int)p.rooms.size() > 0 && seen_ < total_ && seen_ < kMaxRooms;
        if (!partial_) {   // the refresh is complete: publish it, newest first (re-psn room ids count up)
            rooms_ = pending_;
            std::sort(rooms_.begin(), rooms_.end(), [](const RoomEntry& a, const RoomEntry& b) { return a.id > b.id; });
            updated_ = true; updated_at_ = now; open_ = std::max(0, total_ - skipped_);
        }
    }
    // The request failed (no answer, an ERROR, a malformed list): the last list stays, with its age.
    void failed(const std::string& why) { in_flight_ = false; partial_ = false; error_ = why; }

    std::vector<RoomEntry> rooms(Tab t = Tab::All) const
    {
        std::vector<RoomEntry> v;
        for (const RoomEntry& e : rooms_) if (in_tab(e.mode, t)) v.push_back(e);
        return v;
    }
    int count(Tab t) const { int n = 0; for (const RoomEntry& e : rooms_) n += in_tab(e.mode, t) ? 1 : 0; return n; }
    // Quick Play (port side): a room of the tab with rollback, not of another version, not marked locked; the fullest first (it starts soonest),
    // then the newest. false = none (the page offers Create a Room).
    bool quick_pick(Tab t, RoomEntry* out) const
    {
        const RoomEntry* best = nullptr;
        for (const RoomEntry& e : rooms_) {   // newest first already
            if (!in_tab(e.mode, t) || !e.rollback || e.ver == Ver::Other || e.locked || e.members >= e.max) continue;
            if (!best || e.members > best->members) best = &e;
        }
        if (best && out) *out = *best;
        return best != nullptr;
    }
    // the hub's "Newest" peek
    std::vector<RoomEntry> newest(size_t n) const { std::vector<RoomEntry> v(rooms_.begin(), rooms_.begin() + std::min(n, rooms_.size())); return v; }
    // "Rooms open": the server's count of open rooms of this game (rendezvous rooms taken out), -1 before the first answer
    int rooms_open() const { return updated_ ? open_ : -1; }
    bool has_data() const { return updated_; }
    bool stale(uint64_t now) const { return !updated_ || now - updated_at_ > kStaleMs; }
    const std::string& error() const { return error_; }
    uint64_t age_ms(uint64_t now) const { return updated_ && now >= updated_at_ ? now - updated_at_ : 0; }
    std::string updated_text(uint64_t now) const
    {
        if (!updated_) return in_flight_ ? "Searching..." : "Not updated yet";
        const uint64_t s = age_ms(now) / 1000;
        if (s < 2) return "updated just now";
        if (s < 60) return "updated " + std::to_string(s) + " s ago";
        if (s < 3600) return "updated " + std::to_string(s / 60) + " min ago";
        return "updated over an hour ago";
    }
private:
    Context c_;
    std::vector<RoomEntry> rooms_, pending_;
    int total_ = 0, seen_ = 0, skipped_ = 0, open_ = 0;
    bool in_flight_ = false, partial_ = false, asked_ = false, updated_ = false;
    uint64_t asked_at_ = 0, updated_at_ = 0;
    std::string error_;
};

}  // namespace jor

#endif
