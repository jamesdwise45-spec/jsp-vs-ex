// jsp_online_recent.h -- ENHANCEMENT (online menus, Recent opponents; not wired yet): the last opponents of this PC, kept in a small local file.
// Header only: installer/tools/online_recent_test.cpp runs it on the host. Design: D:\jsp-audit\ui\DATA-BACKENDS.md.
//
// Privacy: OPT-IN (JSP_ONLINE_RECENT=1; unset or anything else = nothing is recorded, and the menu should offer the switch). Each entry holds
// only the online name (as the room showed it), the mode, the time, a server TAG (8 hex digits of FNV-1a of the normalised server) and the server's
// host NAME when it is a name (an IP literal is never stored: a home server's address is a person's address), and the native room id (re-psn
// counts room ids up; it says nothing about a player). Never an address, a port, a user id or a Discord id. Capped (kDefaultCap, at most kMaxCap).
// File: recent_opponents.txt in the per-game folder (jsp_online.cpp resolve_dirs "game": the exe folder when portable, else %APPDATA%\JSP Fan Revival),
// beside play_settings.txt. The caller picks the path; this file only reads and writes the path it is given.
//
// "Invite back": re-psn has no direct messages, so an invite is a meeting place both players pick: invite_key(a, b, server) is the same on both PCs
// (order of the names does not matter) and can key a private rendezvous room, as the native-room pair key does for rollback (jsp_net_repsn.h).
#ifndef JSP_ONLINE_RECENT_H
#define JSP_ONLINE_RECENT_H

#include "jsp_online_rooms.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace jorc {

constexpr const char* kKeyRecent = "JSP_ONLINE_RECENT";        // "1" = keep recent opponents (opt-in)
constexpr const char* kKeyRecentMax = "JSP_ONLINE_RECENT_MAX";  // 1..kMaxCap, default kDefaultCap
constexpr int kDefaultCap = 10, kMaxCap = 20;
constexpr const char* kFileName = "recent_opponents.txt";
constexpr size_t kLabelMax = 64;
inline bool enabled(const char* v) { return v && v[0] == '1' && !v[1]; }
inline int cap_of(const char* v)
{
    if (!v || !*v) return kDefaultCap;
    char* e = nullptr; const long n = std::strtol(v, &e, 10);
    return (*e || n < 1 || n > kMaxCap) ? kDefaultCap : (int)n;
}

// An online name: 1..16 of letters, digits, '-' and '_' (np_psnr's names are 3..16 starting with a letter; the store is a little looser).
// A rollback client's derived name ("Bob-rb", jsp_net_repsn.h rollback_name) is given back as the player's name; a hashed long one is refused.
inline bool valid_name(const std::string& n)
{
    if (n.empty() || n.size() > 16) return false;
    for (char c : n) if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    return true;
}
inline std::string player_name(const std::string& n)
{
    if (n.size() > 3 && n.compare(n.size() - 3, 3, "-rb") == 0) return n.substr(0, n.size() - 3);
    if (n.size() == 16 && n[11] == '-') return std::string();   // rollback_name's hashed form: the real name is not known
    return n;
}
inline std::string server_tag(const std::string& server)
{
    const std::string s = jor::server_norm(server);
    if (s.empty()) return std::string();
    char b[12]; std::snprintf(b, sizeof b, "%08x", (unsigned)jor::fnv1a(s)); return b;
}
// The host part of a server when it is a NAME (has a letter, no IPv6 colons, no brackets); "" for an IP literal or anything odd.
inline std::string server_label(const std::string& server)
{
    std::string s = jor::server_norm(server);
    if (s.empty() || s[0] == '[' || std::count(s.begin(), s.end(), ':') > 1) return std::string();
    const size_t c = s.find(':'); if (c != std::string::npos) s.resize(c);
    bool letter = false;
    for (char ch : s) {
        if (ch >= 'a' && ch <= 'z') letter = true;
        else if (!((ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_')) return std::string();
    }
    if (!letter || s.size() > kLabelMax) return std::string();
    for (size_t i = 0; i < s.size(); i = s.find('.', i) == std::string::npos ? s.size() : s.find('.', i) + 1)   // "0x7f.1" is an IPv4 literal to some resolvers
        if (s.compare(i, 2, "0x") == 0) return std::string();
    return s;
}
// the same on both PCs: the two names in lower case, sorted, and the server tag; 0 never
inline uint64_t invite_key(const std::string& a, const std::string& b, const std::string& server)
{
    std::string x = jor::lower(a), y = jor::lower(b);
    if (y < x) std::swap(x, y);
    const std::string k = x + "|" + y + "|" + server_tag(server);
    uint64_t h = 1469598103934665603ull;
    for (char ch : k) { h ^= (uint8_t)ch; h *= 1099511628211ull; }
    return h ? h : 1;
}

struct Opponent {
    std::string name;          // online name
    jor::Mode mode = jor::Mode::Unknown;
    int64_t when = 0;          // unix seconds (the caller's clock)
    std::string server_tag;    // server_tag(server)
    std::string server_label;  // server_label(server): "" for an IP literal
    uint64_t room = 0;         // the native room id (0 = not known)
};
// "just now", "5 min ago", "3 h ago", "yesterday", "4 days ago", "a while ago"
inline std::string when_text(int64_t when, int64_t now)
{
    if (when <= 0 || now < when) return "just now";
    const int64_t s = now - when;
    if (s < 60) return "just now";
    if (s < 3600) return std::to_string(s / 60) + " min ago";
    if (s < 86400) return std::to_string(s / 3600) + " h ago";
    if (s < 2 * 86400) return "yesterday";
    if (s < 60 * 86400) return std::to_string(s / 86400) + " days ago";
    return "a while ago";
}

class RecentStore {
public:
    explicit RecentStore(int cap = kDefaultCap) : cap_(cap < 1 ? 1 : cap > kMaxCap ? kMaxCap : cap) {}
    // Add (or refresh) one opponent met on `server`: newest first, one entry per name and server. false = refused (bad name, this player, no server).
    bool add(const std::string& name_in, jor::Mode mode, int64_t when, const std::string& server, uint64_t room, const std::string& self)
    {
        const std::string name = player_name(name_in), tag = server_tag(server);
        if (!valid_name(name) || tag.empty() || jor::lower(name) == jor::lower(player_name(self))) return false;
        Opponent o; o.name = name; o.mode = mode; o.when = when; o.server_tag = tag; o.server_label = server_label(server); o.room = room;
        put(o);
        return true;
    }
    const std::vector<Opponent>& list() const { return v_; }
    // the entries of one server (the menu shows those it can invite on)
    std::vector<Opponent> on_server(const std::string& server) const
    {
        std::vector<Opponent> r; const std::string tag = server_tag(server);
        for (const Opponent& o : v_) if (o.server_tag == tag) r.push_back(o);
        return r;
    }
    void forget(const std::string& name, const std::string& tag)
    {
        for (size_t i = 0; i < v_.size(); i++) if (same(v_[i], name, tag)) { v_.erase(v_.begin() + i); return; }
    }
    void clear() { v_.clear(); }
    int cap() const { return cap_; }

    // one line per entry: v1|name|mode|when|tag|label|room (no '|' can be in a valid field)
    std::string serialize() const
    {
        std::string s = "# J-Stars recent opponents (local only: online names, mode, time, server name; no addresses)\n";
        for (const Opponent& o : v_)
            s += "v1|" + o.name + "|" + jor::mode_key(o.mode) + "|" + std::to_string((long long)o.when) + "|" + o.server_tag + "|" + o.server_label + "|" + std::to_string((unsigned long long)o.room) + "\n";
        return s;
    }
    // Replaces the list with the file's valid lines (bad ones are skipped, the newest first order of the file is kept, at most cap). Returns the count.
    int parse(const std::string& text)
    {
        v_.clear();
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            std::vector<std::string> f; size_t i = 0;
            for (;;) { const size_t e = line.find('|', i); f.push_back(line.substr(i, e == std::string::npos ? std::string::npos : e - i)); if (e == std::string::npos) break; i = e + 1; }
            if (f.size() != 7 || f[0] != "v1") continue;
            Opponent o;
            o.name = f[1]; o.mode = jor::mode_from_key(f[2]);
            if (!valid_name(o.name) || !digits(f[3], 19) || f[4].size() != 8 || f[4].find_first_not_of("0123456789abcdef") != std::string::npos || !digits(f[6], 20)) continue;
            o.when = std::strtoll(f[3].c_str(), nullptr, 10); o.server_tag = f[4];
            o.server_label = server_label(f[5]) == f[5] ? f[5] : std::string();   // an IP literal or anything odd is dropped, not kept
            o.room = std::strtoull(f[6].c_str(), nullptr, 10);
            bool dup = false; for (const Opponent& x : v_) dup = dup || same(x, o.name, o.server_tag);
            if (!dup && (int)v_.size() < cap_) v_.push_back(o);
        }
        return (int)v_.size();
    }
    bool load_file(const std::string& path)
    {
        std::ifstream f(path, std::ios::binary);
        if (!f) { v_.clear(); return false; }
        std::stringstream ss; ss << f.rdbuf();
        parse(ss.str()); return true;
    }
    // written to path.tmp first, then moved over path (a crash leaves the old file or the new one)
    bool save_file(const std::string& path) const
    {
        const std::string tmp = path + ".tmp";
        { std::ofstream f(tmp, std::ios::binary | std::ios::trunc); if (!f) return false; f << serialize(); if (!f.good()) return false; }
        std::remove(path.c_str());
        return std::rename(tmp.c_str(), path.c_str()) == 0;
    }
private:
    static bool digits(const std::string& s, size_t max) { return !s.empty() && s.size() <= max && s.find_first_not_of("0123456789") == std::string::npos; }
    static bool same(const Opponent& o, const std::string& name, const std::string& tag) { return o.server_tag == tag && jor::lower(o.name) == jor::lower(name); }
    void put(const Opponent& o)
    {
        forget(o.name, o.server_tag);
        v_.insert(v_.begin(), o);
        if ((int)v_.size() > cap_) v_.resize(cap_);
    }
    int cap_;
    std::vector<Opponent> v_;
};

}  // namespace jorc

#endif
