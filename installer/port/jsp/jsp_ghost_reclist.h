// jsp_ghost_reclist.h -- ENHANCEMENT (opt-in, off until used): ghost creative control, the player's recording list (lane 3,
// GHOST_CREATIVE_CONTROL_DESIGN 2.1). Reads only the '#' header lines of run\ghost_rec\*.csv, the first row and the file's last row
// (cheap), so the Workshop can list the matches and the builder can take "all my recordings for this character" (v1).
// Pure std C++ (file reads only), so installer/tools/ghost_build_parity_test.sh runs it on the host.
//
// The player's own side (design 2.1): the recorded slot (local_slot) is driven by this PC's pad (ctl 0), and the file is not the online
// peer's side ("# side opponent", the _opp.csv files: someone else's play, never "My ghost"). Offline recordings and the online rollback
// recordings of this PC's side (_net.csv, "# online 1") both count. scan_headers leaves every other file out.
//
// Recordings are private player data: RecInfo.file is the full path for the builder; a log names only file_base(file).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace jgp {

struct RecInfo {
    std::string file;                  // the full path (a log uses file_base)
    uint32_t day = 0;                  // YYYYMMDD of the fight start ("# date", else the file name), 0 unknown (lane 1's convention)
    int chars[4] = { -1, -1, -1, -1 }, local = 0, stage = -1, secs = 0;
    bool online = false, opp_side = false, vs_human = false;
    std::string tag;                   // the local slot's "# player" tag, "" none
    // additive (L.5, lane 3b): per-slot control (0 pad, 2 CPU, -1 not in the fight) and team, the time limit and the recorder format
    int ctl[4] = { -1, -1, -1, -1 }, team[4] = { -1, -1, -1, -1 };
    int time_limit = -1, format = 0;
    int my_char() const { return local >= 0 && local < 4 ? chars[local] : -1; }
    bool own_side() const { return local >= 0 && local < 4 && ctl[local] == 0 && chars[local] >= 0 && !opp_side; }
};

inline std::string file_base(const std::string& p)
{
    const size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}

namespace rl_detail {
inline bool all_digits(const std::string& s, size_t a, size_t n)
{
    if (a + n > s.size()) return false;
    for (size_t i = a; i < a + n; i++) if (s[i] < '0' || s[i] > '9') return false;
    return true;
}
// YYYYMMDD from "YYYYMMDD-HHMMSS..." when it is a real calendar day, else 0
inline uint32_t day_of(const std::string& s)
{
    if (!all_digits(s, 0, 8)) return 0;
    const uint32_t v = (uint32_t)std::strtoul(s.substr(0, 8).c_str(), nullptr, 10);
    const uint32_t y = v / 10000, m = v / 100 % 100, d = v % 100;
    static const int kDays[] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (y < 2000 || m < 1 || m > 12 || d < 1 || (int)d > kDays[m - 1]) return 0;
    if (m == 2 && d == 29 && !((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 0;
    return v;
}
inline std::string trim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
    return s.substr(a, b - a);
}
inline bool to_int(const std::string& s, int* v)
{
    if (s.empty()) return false;
    char* e = nullptr; const long x = std::strtol(s.c_str(), &e, 10);
    if (!e || *e || x < -100000 || x > 100000) return false;
    *v = (int)x; return true;
}
inline bool row_tick(const std::string& row, long* t)
{
    if (row.empty() || row[0] < '0' || row[0] > '9') return false;
    *t = std::strtol(row.c_str(), nullptr, 10); return true;
}
}  // namespace rl_detail

// One file: false when it is not a ghost recording (no "# jsp ghost recording" line or no column line in the first 64 lines).
inline bool scan_header(const std::string& path, RecInfo* r)
{
    using namespace rl_detail;
    *r = RecInfo(); r->file = path;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    char buf[1024]; bool magic = false, cols = false; std::string first_row;
    std::vector<std::pair<int, std::string>> tags;
    for (int ln = 0; ln < 64 && std::fgets(buf, sizeof buf, f); ln++) {
        const std::string l = trim(buf);
        if (l.rfind("tick,", 0) == 0) {
            cols = true;
            while (std::fgets(buf, sizeof buf, f)) { const std::string x = trim(buf); if (!x.empty() && x[0] != '#') { first_row = x; break; } }
            break;
        }
        if (l.empty() || l[0] != '#') continue;
        const std::string b = trim(l.substr(1));
        const size_t sp = b.find(' ');
        const std::string k = b.substr(0, sp), v = sp == std::string::npos ? "" : trim(b.substr(sp + 1));
        int n = 0;
        if (b.rfind("jsp ghost recording, format ", 0) == 0) { magic = true; to_int(b.substr(28), &r->format); }
        else if (k == "date") r->day = day_of(v);
        else if (k == "stage" && to_int(v, &n)) r->stage = n;
        else if (k == "time_limit" && to_int(v, &n)) r->time_limit = n;
        else if (k == "local_slot" && to_int(v, &n)) r->local = n;
        else if (k == "online") r->online = v == "1";
        else if (k == "side") r->opp_side = v == "opponent";
        else if (k == "player") { const size_t s2 = v.find(' '); if (s2 != std::string::npos && to_int(v.substr(0, s2), &n)) tags.push_back({ n, trim(v.substr(s2 + 1)) }); }
        else if (k == "slots") {
            const size_t c = v.find(':');
            if (c != std::string::npos) {
                const std::string rest = v.substr(c + 1); size_t q = 0;
                for (int s = 0; s < 4; s++) {
                    while (q < rest.size() && rest[q] == ' ') q++;
                    if (q >= rest.size()) break;
                    size_t e = rest.find(' ', q); if (e == std::string::npos) e = rest.size();
                    int a = -1, bb = -1, cc = -1;
                    if (std::sscanf(rest.substr(q, e - q).c_str(), "%d/%d/%d", &a, &bb, &cc) == 3) { r->chars[s] = a; r->ctl[s] = bb; r->team[s] = cc; }
                    q = e;
                }
            }
        }
    }
    for (auto& t : tags) if (t.first == r->local) r->tag = t.second;
    if (cols) {   // the length: the last full row's tick minus the first row's, at 30 ticks a second
        std::fseek(f, 0, SEEK_END);
        const long size = std::ftell(f), from = size > 8192 ? size - 8192 : 0;
        std::fseek(f, from, SEEK_SET);
        std::string tail(size_t(size > from ? size - from : 0), '\0');
        tail.resize(tail.empty() ? 0 : std::fread(&tail[0], 1, tail.size(), f));
        size_t e = tail.size(); long last = -1, first = -1;
        if (e && tail[e - 1] != '\n') { const size_t s = tail.rfind('\n'); e = s == std::string::npos ? 0 : s; }   // a cut last line is not a row
        for (int tries = 0; tries < 8 && e > 0; tries++) {
            size_t s = tail.rfind('\n', e - 1); s = s == std::string::npos ? 0 : s + 1;
            if (row_tick(trim(tail.substr(s, e - s)), &last)) break;
            if (s == 0) break;
            e = s - 1;
        }
        if (last >= 0 && row_tick(first_row, &first) && last >= first) r->secs = (int)((last - first) / 30);
    }
    std::fclose(f);
    if (!r->day) r->day = day_of(file_base(path));
    if (r->local >= 0 && r->local < 4) {
        const int me = r->team[r->local];
        for (int k = 0; k < 4; k++) if (k != r->local && r->chars[k] >= 0 && r->team[k] != me && r->ctl[k] == 0) r->vs_human = true;
    }
    return magic && cols;
}

// The player's own recordings among `files` (*.csv only; *.part and other names skipped): offline fights and this PC's side of online
// rollback fights (_net); never the online peer's side (_opp, "# side opponent") or a fight whose recorded slot was not a pad.
inline std::vector<RecInfo> scan_headers(const std::vector<std::string>& files)
{
    std::vector<RecInfo> out;
    for (const std::string& p : files) {
        if (p.size() < 4 || p.compare(p.size() - 4, 4, ".csv") != 0) continue;
        RecInfo r;
        if (scan_header(p, &r) && r.own_side()) out.push_back(r);
    }
    return out;
}

}  // namespace jgp
