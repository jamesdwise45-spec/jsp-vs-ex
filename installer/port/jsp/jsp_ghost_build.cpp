// jsp_ghost_build.cpp -- ENHANCEMENT (opt-in, off until used): the in-game ghost builder (see jsp_ghost_build.h). A line-for-line port of
// installer/tools/ghost_build.py's `build --source pad` path; every function below names its Python original, and keeps its order of
// work, its tie rules (Counter.most_common keeps first-seen order on equal counts) and its float steps (doubles, Python's round half to
// even, floor division), because the parity test compares the two files byte for byte. No game calls: the host test builds this file
// with -DJSP_GHOST_BUILD_MAIN as a command line.
#include "jsp_ghost_build.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#include <unordered_map>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX   // windows.h's min / max macros break std::min / std::max (VS LLVM clang)
#endif
#include <windows.h>
#endif

namespace jgb {
namespace {

// ---------------------------------------------------------------- constants (ghost_build.py)
constexpr int NEUTRAL = 0, MOVE = 1, LIGHT = 2, HEAVY = 3, SPECIAL = 4, AIR = 5, GUARD = 6, HIT = 7, U = 15;
constexpr int fD = 0, fH = 1, fA = 2, fS = 3, fO = 4, fL = 5, fP = 6, fM = 7, fC = 8;
constexpr int MASK_ALL = 0x1FF & ~(1 << fL);
constexpr int64_t FIGHT_BUTTONS = 0xFF00 | 0x0002 | 0x0004;
constexpr int64_t SQ = 0x8000, TRI = 0x1000, CIR = 0x2000, X = 0x4000, R1 = 0x0800, R2 = 0x0200, L1 = 0x0400, L2 = 0x0100;
constexpr int MAX_STEPS = 16, MAX_TICKS = 45, STRING_GAP = 24, STRING_TICKS = 90;
constexpr double DIST[5] = { 2.5, 5.0, 9.0, 15.0, 25.0 };
constexpr double H_LO = -1.5, H_HI = 1.5, A_FRONT = 60.0, A_SIDE = 120.0, AIR_Y = 100.0;
constexpr int64_t HP_LOW = 300, HP_GAP = 150, VG0 = 2500, VG1 = 7500;
constexpr int MIN_COUNT[4] = { 6, 4, 3, 2 };
struct LevelRow { double temp; int delay_add, delay_mode, mistakes, punish; };
constexpr LevelRow LEVELS[4] = { { 1.8, 10, 0, 250, 0 }, { 1.4, 6, 0, 120, 70 }, { 1.15, 3, 0, 50, 60 }, { 1.0, 0, 0, 0, 50 } };
constexpr int NGRAM_HIT_WINDOW = 12, NGRAM_MIN = 3, NGRAM_ANY = 2;
constexpr int I_IN_GAME = 2, I_OWNER_TOOL = 4, I_OPPONENT_SIDE = 16;
constexpr int64_t DAY0 = 1767225600;
constexpr int VERSION = 1, HEADER = 160;
constexpr int64_t STICK_BITS = 0xF | (1 << 20);
constexpr double kPi = 3.141592653589793;   // math.pi

// Python helpers
inline int64_t floordiv(int64_t a, int64_t b) { int64_t q = a / b; if ((a % b != 0) && ((a < 0) != (b < 0))) q--; return q; }
inline int64_t pymod(int64_t a, int64_t b) { int64_t r = a % b; if (r != 0 && ((r < 0) != (b < 0))) r += b; return r; }
inline int64_t pyround(double v) { return (int64_t)std::nearbyint(v); }   // round half to even (the default rounding mode)

// str.strip() for the ASCII whitespace Python strips
inline bool pyspace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\x0b' || c == '\x0c' || (c >= '\x1c' && c <= '\x1f'); }
std::string strip(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && pyspace(s[a])) a++;
    while (b > a && pyspace(s[b - 1])) b--;
    return s.substr(a, b - a);
}
std::vector<std::string> split_ws(const std::string& s)   // str.split()
{
    std::vector<std::string> out; size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && pyspace(s[i])) i++;
        if (i >= s.size()) break;
        size_t j = i; while (j < s.size() && !pyspace(s[j])) j++;
        out.push_back(s.substr(i, j - i)); i = j;
    }
    return out;
}
std::vector<std::string> split_on(const std::string& s, char c)   // str.split(c)
{
    std::vector<std::string> out; size_t a = 0;
    for (;;) { const size_t b = s.find(c, a); if (b == std::string::npos) { out.push_back(s.substr(a)); break; } out.push_back(s.substr(a, b - a)); a = b + 1; }
    return out;
}
struct BadValue {};
// int(str): whitespace around, a sign, digits with single underscores between them
int64_t pyint(const std::string& raw)
{
    const std::string s = strip(raw);
    size_t i = 0; bool neg = false;
    if (i < s.size() && (s[i] == '+' || s[i] == '-')) { neg = s[i] == '-'; i++; }
    if (i >= s.size()) throw BadValue();
    int64_t v = 0; bool digit = false;
    for (; i < s.size(); i++) {
        const char c = s[i];
        if (c >= '0' && c <= '9') { v = v * 10 + (c - '0'); digit = true; }
        else if (c == '_' && digit && i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '9') digit = false;
        else throw BadValue();
    }
    if (!digit) throw BadValue();
    return neg ? -v : v;
}
// float(str): decimal / exponent / inf / nan (no hex)
double pyfloat(const std::string& raw)
{
    std::string s = strip(raw), t;
    for (size_t i = 0; i < s.size(); i++) {
        const char c = s[i];
        if (c == '_') { if (i == 0 || i + 1 >= s.size() || !(s[i - 1] >= '0' && s[i - 1] <= '9') || !(s[i + 1] >= '0' && s[i + 1] <= '9')) throw BadValue(); continue; }
        if (c == 'x' || c == 'X' || c == 'p' || c == 'P') throw BadValue();
        t += c;
    }
    if (t.empty()) throw BadValue();
    char* e = nullptr;
    const double v = std::strtod(t.c_str(), &e);
    if (!e || *e) throw BadValue();
    return v;
}

// ---------------------------------------------------------------- recordings (Rec, load_recs)
struct Fighter { std::vector<int64_t> ok, hp, hpmax, act; std::vector<double> x, y, z, yaw; };
struct Pad { int64_t b, lx, ly; bool operator==(const Pad& o) const { return b == o.b && lx == o.lx && ly == o.ly; } };
struct Obs { int64_t ok; double x, y, z, yaw; int64_t hp, hpmax, act; };

int64_t aw_buttons(int64_t w)
{
    static const std::pair<int, int64_t> AW[] = { { 4, SQ }, { 13, SQ }, { 5, TRI }, { 15, TRI }, { 6, CIR }, { 17, CIR }, { 7, X }, { 8, R1 }, { 9, R2 },
        { 10, L2 }, { 12, L1 }, { 14, R1 | SQ }, { 16, R1 | TRI }, { 19, R1 | CIR }, { 22, R1 | X }, { 23, 0x0002 }, { 11, 0x0004 }, { 24, 0x0004 } };
    int64_t b = 0;
    for (auto& p : AW) if ((w >> p.first) & 1) b |= p.second;
    if ((w >> 18) & 1) b |= CIR;
    return b & FIGHT_BUTTONS;
}
int64_t stick_bits(int64_t lx, int64_t ly)
{
    const double x = (lx - 128) / 127.5, y = (ly - 128) / 127.5; int64_t w = 0;
    if (y < -0.5) w |= 1;
    if (y > 0.5) w |= 2;
    if (x < -0.5) w |= 4;
    if (x > 0.5) w |= 8;
    if (w) w |= 1 << 20;
    return w;
}
// pad_from_action_words
std::vector<Pad> pad_from_action_words(const std::vector<Pad>& pad, const std::vector<int64_t>& aw, const std::vector<int>& shifts)
{
    const int64_t n = (int64_t)pad.size(); int64_t best = -1; int shift = 0;
    for (int sh : shifts) {
        int64_t agree = 0;
        for (int64_t t = (std::max<int64_t>)(0, -sh); t < n - (std::max)(0, sh); t++)
            if (aw[t + sh] >= 0 && (aw[t + sh] & STICK_BITS) == stick_bits(pad[t].lx, pad[t].ly)) agree++;
        if (agree > best) { best = agree; shift = sh; }
    }
    std::vector<Pad> out; out.reserve(pad.size());
    for (int64_t t = 0; t < n; t++) {
        const int64_t w = (t + shift >= 0 && t + shift < n) ? aw[t + shift] : -1;
        out.push_back(w >= 0 ? Pad{ aw_buttons(w), pad[t].lx, pad[t].ly } : pad[t]);
    }
    return out;
}

struct Rec {
    std::string path;
    std::map<std::string, std::string> meta;
    std::vector<std::vector<int64_t>> slots;
    std::map<int64_t, std::string> players;
    std::string build;
    int64_t local = 0;
    int64_t n = 0;
    Fighter f[4];
    std::vector<int64_t> aw[4]; bool has_aw[4] = {};
    std::vector<int64_t> combo; bool has_combo = false;
    std::vector<Pad> pad;
    std::vector<std::array<int64_t, 2>> vg;
    bool online = false, opp_side = false, has_act = false;
    int64_t trimmed = 0;

    int64_t team(int k) const { return (k < (int)slots.size() && slots[k][2] >= 0) ? slots[k][2] : (k < 2 ? 0 : 1); }
    int64_t chr(int k) const { return k < (int)slots.size() ? slots[k][0] : -1; }
    Obs obs(int k, int64_t t) const { const Fighter& F = f[k]; return Obs{ F.ok[t], F.x[t], F.y[t], F.z[t], F.yaw[t], F.hp[t], F.hpmax[t], F.act[t] }; }
    int opponent(int k, int64_t t) const
    {
        const Fighter& me = f[k];
        if (!me.ok[t]) return -1;
        int best = -1; double bd = 1e18;
        for (int j = 0; j < 4; j++) {
            if (team(j) == team(k) || !f[j].ok[t] || f[j].hp[t] <= 0) continue;
            const double dx = f[j].x[t] - me.x[t], dz = f[j].z[t] - me.z[t];
            const double d = dx * dx + dz * dz;   // Python: dx ** 2 + dz ** 2 (the same double steps)
            if (d < bd) { bd = d; best = j; }
        }
        return best;
    }
};

// universal newlines: \r\n and lone \r become \n
std::vector<std::string> read_lines(const std::string& path, bool* ok)
{
    std::ifstream in(path, std::ios::binary);
    std::vector<std::string> out;
    if (!in) { *ok = false; return out; }
    std::stringstream ss; ss << in.rdbuf();
    const std::string d = ss.str();
    std::string cur;
    for (size_t i = 0; i < d.size(); i++) {
        const char c = d[i];
        if (c == '\r') { out.push_back(cur + "\n"); cur.clear(); if (i + 1 < d.size() && d[i + 1] == '\n') i++; }
        else if (c == '\n') { out.push_back(cur + "\n"); cur.clear(); }
        else cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    *ok = true;
    return out;
}

// Rec.__init__: false = skipped (OSError / KeyError / ValueError in Python), with *why
bool read_rec(const std::string& path, Rec* r, std::string* why)
{
    bool ok = false;
    const std::vector<std::string> lines = read_lines(path, &ok);
    if (!ok) { *why = "cannot read"; return false; }
    r->path = path;
    std::vector<std::string> cols; bool have_cols = false;
    std::vector<std::vector<std::string>> rows;
    for (const std::string& raw : lines) {
        const std::string line = strip(raw);
        if (line.empty()) continue;
        if (line[0] == '#') {
            const std::string b = strip(line.substr(1));
            const size_t sp = b.find(' ');
            if (sp != std::string::npos) r->meta[b.substr(0, sp)] = b.substr(sp + 1);
            continue;
        }
        if (line.rfind("tick", 0) == 0) { cols = split_on(line, ','); have_cols = true; continue; }
        std::vector<std::string> c = split_on(line, ',');
        if (!have_cols || c.size() != cols.size()) continue;
        rows.push_back(std::move(c));
    }
    std::map<std::string, size_t> ix;
    for (size_t i = 0; i < cols.size(); i++) ix[cols[i]] = i;
    try {
        auto it = r->meta.find("slots");
        const std::string s = it == r->meta.end() ? "" : it->second;
        const size_t colon = s.find(':');
        if (colon != std::string::npos) {
            for (const std::string& t : split_ws(s.substr(colon + 1))) {
                std::vector<int64_t> a;
                for (const std::string& v : split_on(t, '/')) a.push_back(pyint(v));
                if (a.size() < 3) { *why = "slots"; return false; }   // Python would fail later on this tuple
                r->slots.push_back(a);
            }
        }
        for (const std::string& raw : lines) {   // "# player <slot> <tag>" lines, before the first non-'#' line
            if (raw.rfind("# player ", 0) == 0) {
                const std::vector<std::string> q = split_ws(raw);
                bool dig = q.size() == 4 && !q[2].empty();
                if (dig) for (char c : q[2]) dig &= c >= '0' && c <= '9';
                if (dig) r->players[pyint(q[2])] = q[3];
            } else if (raw.empty() || raw[0] != '#') break;
        }
        it = r->meta.find("build"); r->build = it == r->meta.end() ? "00000000" : it->second;
        it = r->meta.find("local_slot"); r->local = it == r->meta.end() ? 0 : pyint(it->second);
        r->n = (int64_t)rows.size();
        auto col = [&](const std::string& name) -> size_t { auto c = ix.find(name); if (c == ix.end()) throw BadValue(); return c->second; };
        for (int k = 0; k < 4; k++) {
            const std::string p = "f" + std::to_string(k) + "_";
            const size_t cok = col(p + "ok"), cx = col(p + "x"), cy = col(p + "y"), cz = col(p + "z"), cyaw = col(p + "yaw"), chp = col(p + "hp"),
                         chm = col(p + "hpmax"), cact = col(p + "act"), cmot = col(p + "mot");
            Fighter& F = r->f[k];
            for (auto& row : rows) {
                F.ok.push_back(pyint(row[cok])); F.x.push_back(pyfloat(row[cx])); F.y.push_back(pyfloat(row[cy])); F.z.push_back(pyfloat(row[cz]));
                F.yaw.push_back(pyfloat(row[cyaw])); F.hp.push_back(pyint(row[chp])); F.hpmax.push_back(pyint(row[chm])); F.act.push_back(pyint(row[cact]));
                (void)pyint(row[cmot]);
            }
        }
        for (int k = 0; k < 4; k++) {
            auto c = ix.find("f" + std::to_string(k) + "_aw");
            if (c != ix.end()) { r->has_aw[k] = true; for (auto& row : rows) r->aw[k].push_back(pyint(row[c->second])); }
        }
        { auto c = ix.find("combo"); if (c != ix.end()) { r->has_combo = true; for (auto& row : rows) r->combo.push_back(pyint(row[c->second])); } }
        for (int k = 0; k < 4; k++) { auto c = ix.find("f" + std::to_string(k) + "_dmg"); if (c != ix.end()) for (auto& row : rows) (void)pyint(row[c->second]); }
        for (auto& row : rows) r->pad.push_back(Pad{ pyint(row[1]), pyint(row[2]), pyint(row[3]) });
        it = r->meta.find("online"); r->online = it != r->meta.end() && it->second == "1";
        it = r->meta.find("side"); r->opp_side = it != r->meta.end() && it->second == "opponent";
        if (r->local < 0 || r->local > 3) { *why = "local slot"; return false; }
        if (r->has_aw[r->local]) r->pad = pad_from_action_words(r->pad, r->aw[r->local], r->online ? std::vector<int>{ -1, 0, 1 } : std::vector<int>{ 0, 1 });
        for (auto& row : rows) r->vg.push_back({ pyint(row[8]), pyint(row[9]) });
    } catch (const BadValue&) { *why = "a value that is not a number"; return false; }
    r->has_act = ix.count("f0_act") > 0;
    // cut the rows after the last change of any fighter's place, action or health (+30 ticks)
    int64_t last = 0;
    for (int64_t t = 1; t < r->n; t++)
        for (const Fighter& F : r->f)
            if (F.x[t] != F.x[t - 1] || F.z[t] != F.z[t - 1] || F.act[t] != F.act[t - 1] || F.hp[t] != F.hp[t - 1]) { last = t; break; }
    const int64_t cut = (std::min)(r->n, last + 30);
    r->trimmed = r->n - cut;
    if (r->trimmed > 0) {
        r->n = cut; r->pad.resize(cut); r->vg.resize(cut);
        for (int k = 0; k < 4; k++) if (r->has_aw[k]) r->aw[k].resize(cut);
        if (r->has_combo) r->combo.resize(cut);
        for (Fighter& F : r->f) { F.ok.resize(cut); F.hp.resize(cut); F.hpmax.resize(cut); F.act.resize(cut); F.x.resize(cut); F.y.resize(cut); F.z.resize(cut); F.yaw.resize(cut); }
    }
    return true;
}

// ---------------------------------------------------------------- the key
double wrap180(double a) { while (a > 180.0) a -= 360.0; while (a < -180.0) a += 360.0; return a; }
using MoveMap = std::map<int64_t, int>;
int mm_get(const MoveMap& mm, int64_t a) { auto i = mm.find(a); return i == mm.end() ? U : i->second; }
int state_class(const MoveMap& mm, const Obs& o)
{
    if (!o.ok) return U;
    int c = mm_get(mm, o.act);
    if ((c == NEUTRAL || c == MOVE) && o.y > AIR_Y) c = AIR;
    return c;
}
using Feat = std::array<int, 9>;
Feat features(const MoveMap& mm, const Obs& me, const Obs& opp_now, const Obs& opp_then, int64_t vg, int prev)
{
    Feat f; f.fill(U);
    if (me.ok && opp_now.ok) {
        const double dx = opp_now.x - me.x, dz = opp_now.z - me.z;
        const double d = std::sqrt(dx * dx + dz * dz);
        int k = 0;
        while (k < 5 && d >= DIST[k]) k++;
        f[fD] = k;
        const double dy = opp_now.y - me.y;
        f[fH] = dy < H_LO ? 0 : dy > H_HI ? 2 : 1;
        if (d > 1e-4) {
            const double a = std::fabs(wrap180(std::atan2(dx, dz) * 57.29577951308232 - me.yaw));
            f[fA] = a < A_FRONT ? 0 : a < A_SIDE ? 1 : 2;
        } else f[fA] = 0;
        if (me.hpmax > 0 && opp_now.hpmax > 0) {
            const int64_t mf = floordiv(me.hp * 1000, me.hpmax), of = floordiv(opp_now.hp * 1000, opp_now.hpmax);
            f[fP] = mf < HP_LOW ? 0 : mf < of - HP_GAP ? 1 : mf > of + HP_GAP ? 3 : 2;
        }
    }
    f[fS] = state_class(mm, me);
    f[fO] = state_class(mm, opp_then);
    if (vg >= 0) f[fM] = vg < VG0 ? 0 : vg < VG1 ? 1 : 2;
    f[fC] = (prev < 0 || prev > 15) ? U : prev;
    for (int i = 0; i < 9; i++) if (!((MASK_ALL >> i) & 1)) f[i] = U;
    return f;
}
int d3(int d) { return d == U ? U : d <= 1 ? 0 : d <= 3 ? 1 : 2; }
uint64_t make_key(int level, const Feat& f)
{
    int v[9]; for (int& x : v) x = U;
    v[fD] = f[fD]; v[fS] = f[fS];
    if (level <= 2) v[fO] = f[fO];
    if (level <= 1) { v[fH] = f[fH]; v[fA] = f[fA]; }
    if (level == 0) { v[fP] = f[fP]; v[fM] = f[fM]; v[fC] = f[fC]; }
    if (level >= 2) v[fD] = d3(f[fD]);
    uint64_t k = (uint64_t)level << 60;
    for (int i = 0; i < 15; i++) k |= (uint64_t)(i < 9 ? (v[i] & 0xF) : 0xF) << (4 * i);
    return k;
}

// ---------------------------------------------------------------- decisions
struct Step { int64_t b; int d, m; int64_t n; bool operator==(const Step& o) const { return b == o.b && d == o.d && m == o.m && n == o.n; }
              bool operator<(const Step& o) const { return b != o.b ? b < o.b : d != o.d ? d < o.d : m != o.m ? m < o.m : n < o.n; } };
using Chunk = std::vector<Step>;

std::pair<int, int> raw_dir(int64_t lx, int64_t ly, double dead = 40)
{
    const double x = (double)(lx - 128), y = (double)(128 - ly);
    const double m = std::hypot(x, y);
    if (m < dead) return { 0, 0 };
    const int64_t k = pymod(pyround(std::atan2(x, y) / (kPi / 4)), 8);
    return { (int)k + 1, m > 100 ? 2 : 1 };
}
std::vector<std::pair<int64_t, int64_t>> act_changes(const Fighter& F)
{
    std::vector<std::pair<int64_t, int64_t>> out; bool have = false; int64_t prev = 0;
    for (size_t t = 0; t < F.ok.size(); t++) {
        if (!F.ok[t] || F.act[t] < 0) continue;
        if (!have || F.act[t] != prev) out.push_back({ (int64_t)t, F.act[t] });
        prev = F.act[t]; have = true;
    }
    return out;
}
std::set<int64_t> hit_ticks(const Fighter& F)
{
    std::set<int64_t> s;
    for (size_t t = 1; t < F.hp.size(); t++)
        if (F.ok[t] && F.ok[t - 1] && F.hp[t] < F.hp[t - 1]) for (int64_t u = (int64_t)t - 2; u < (int64_t)t + 3; u++) s.insert(u);
    return s;
}
int button_class(int64_t b)
{
    if ((b & (R1 | L1 | L2)) && (b & (SQ | TRI | CIR))) return SPECIAL;
    if (b & SQ) return LIGHT;
    if (b & TRI) return HEAVY;
    if (b & CIR) return SPECIAL;
    if (b & X) return AIR;
    if (b & R1) return GUARD;
    if (b & (R2 | L2)) return MOVE;
    if (b & L1) return SPECIAL;
    return NEUTRAL;
}
// move_map with no dictionary and no override file
MoveMap move_map(const std::vector<Rec>& recs, int64_t ch)
{
    MoveMap mm;
    std::map<int64_t, int64_t> ent, hit, fast, air;
    std::vector<int64_t> order;
    for (const Rec& rec : recs)
        for (int k = 0; k < 4; k++) {
            if (rec.chr(k) != ch) continue;
            const Fighter& F = rec.f[k]; const std::set<int64_t> hits = hit_ticks(F);
            for (auto& [t, a] : act_changes(F)) {
                if (!ent.count(a)) order.push_back(a);
                ent[a]++;
                if (hits.count(t)) hit[a]++;
                if (F.y[t] > AIR_Y) air[a]++;
                if (t + 6 < rec.n && std::hypot(F.x[t + 6] - F.x[t], F.z[t + 6] - F.z[t]) > 1.2) fast[a]++;
            }
        }
    for (int64_t a : order) {
        const double n = (double)ent[a];
        mm[a] = hit[a] >= 0.5 * n ? HIT : air[a] >= 0.6 * n ? AIR : fast[a] >= 0.6 * n ? MOVE : SPECIAL;
    }
    return mm;
}
Chunk chunk_norm(const Chunk& steps, int64_t cap = MAX_TICKS)
{
    Chunk out;
    for (Step s : steps) {
        s.b &= FIGHT_BUTTONS;
        if (s.d == 0) s.m = 0;
        if (s.m == 0) s.d = 0;
        s.n = (std::max<int64_t>)(1, (std::min<int64_t>)(MAX_TICKS, s.n));
        if (!out.empty() && out.back().b == s.b && out.back().d == s.d && out.back().m == s.m && out.back().n + s.n <= MAX_TICKS) out.back().n += s.n;
        else out.push_back(s);
    }
    int64_t tot = 0; Chunk res;
    for (size_t i = 0; i < out.size() && i < (size_t)MAX_STEPS; i++) {
        if (tot >= cap) break;
        const int64_t n = (std::min)(out[i].n, cap - tot);
        res.push_back(Step{ out[i].b, out[i].d, out[i].m, n }); tot += n;
    }
    return res;
}
int chunk_class(const Chunk& steps)
{
    for (const Step& s : steps) if (s.b) { const int c = button_class(s.b); if (c != NEUTRAL) return c; }
    for (const Step& s : steps) if (s.d) return MOVE;
    return NEUTRAL;
}
bool attack_cls(int c) { return c == LIGHT || c == HEAVY || c == SPECIAL; }
using Dec = std::vector<std::pair<int64_t, Chunk>>;
Dec strings(const Dec& dec, int64_t gap = STRING_GAP, int64_t cap = STRING_TICKS)
{
    Dec out; size_t i = 0;
    while (i < dec.size()) {
        const int64_t t = dec[i].first; const Chunk& c = dec[i].second;
        if (!attack_cls(chunk_class(c))) { out.push_back(dec[i]); i++; continue; }
        Chunk steps = c; size_t j = i + 1; int joined = 1;
        while (j < dec.size()) {
            const int64_t t2 = dec[j].first; const Chunk& c2 = dec[j].second; const int64_t tp = dec[j - 1].first;
            if (!attack_cls(chunk_class(c2)) || t2 - tp > gap) break;
            Chunk keep; int64_t tot = 0;
            for (const Step& st : steps) {
                if (tot >= t2 - t) break;
                const int64_t n = (std::min)(st.n, t2 - t - tot); keep.push_back(Step{ st.b, st.d, st.m, n }); tot += n;
            }
            if (tot < t2 - t) keep.push_back(Step{ 0, 0, 0, t2 - t - tot });
            keep.insert(keep.end(), c2.begin(), c2.end());
            const Chunk cand = chunk_norm(keep, cap);
            int64_t sum = 0; for (const Step& s : cand) sum += s.n;
            if ((int)cand.size() >= MAX_STEPS || sum >= cap) break;
            steps = cand; j++; joined++;
        }
        out.push_back({ t, joined > 1 ? chunk_norm(steps, cap) : c });
        i = j;
    }
    return out;
}
// pad_decisions with no dictionary (raw_to_rel is the identity then: offset 0, sign +1)
Dec pad_decisions(const Rec& rec)
{
    const std::vector<Pad>& pads = rec.pad;
    auto norm = [&](int64_t t) { const auto dm = raw_dir(pads[t].lx, pads[t].ly); return std::array<int64_t, 3>{ pads[t].b & FIGHT_BUTTONS, dm.first, dm.second }; };
    std::vector<int64_t> cuts{ 0 }; int64_t last = 0;
    for (int64_t t = 1; t < rec.n; t++) {
        const auto a = norm(t), p = norm(t - 1);
        const int64_t nw = a[0] & ~p[0];
        bool stick = false;
        if ((a[1] != p[1] || a[2] != p[2]) && t + 1 < rec.n) { const auto q = norm(t + 1); stick = q[1] == a[1] && q[2] == a[2]; }
        if (nw || stick || t - last >= 15) { cuts.push_back(t); last = t; }
    }
    cuts.push_back(rec.n);
    Dec out;
    for (size_t i = 0; i + 1 < cuts.size(); i++) {
        const int64_t t = cuts[i], t2 = (std::min)(cuts[i + 1], cuts[i] + MAX_TICKS);
        Chunk steps;
        for (int64_t u = t; u < t2; u++) { const auto a = norm(u); steps.push_back(Step{ a[0], a[1] ? (int)a[1] : 0, (int)a[2], 1 }); }
        out.push_back({ t, chunk_norm(steps) });
    }
    return out;
}
std::vector<int64_t> reaction_samples(const Rec& rec, int k, const MoveMap& mm, std::vector<int64_t> dts)
{
    std::vector<int64_t> out;
    std::sort(dts.begin(), dts.end());
    for (int j = 0; j < 4; j++) {
        if (rec.team(j) == rec.team(k)) continue;
        for (auto& [t, a] : act_changes(rec.f[j])) {
            if (!attack_cls(mm_get(mm, a))) continue;
            const Obs me = rec.obs(k, t), op = rec.obs(j, t);
            if (!(me.ok && op.ok) || std::hypot(op.x - me.x, op.z - me.z) > DIST[2]) continue;
            const auto it = std::upper_bound(dts.begin(), dts.end(), t);
            if (it != dts.end() && 2 <= *it - t && *it - t <= 24) out.push_back(*it - t);
        }
    }
    return out;
}

// ---------------------------------------------------------------- counters with Python's insertion order
template <class K> struct Counter {
    std::vector<std::pair<K, int64_t>> items;
    std::map<K, size_t> pos;
    void add(const K& k, int64_t n = 1) { auto i = pos.find(k); if (i == pos.end()) { pos[k] = items.size(); items.push_back({ k, n }); } else items[i->second].second += n; }
    int64_t total() const { int64_t s = 0; for (auto& p : items) s += p.second; return s; }
    std::vector<std::pair<K, int64_t>> most_common(size_t n) const
    {
        std::vector<std::pair<K, int64_t>> v = items;
        std::stable_sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        if (v.size() > n) v.resize(n);
        return v;
    }
};
struct DecRow { int ri, k; int64_t t; Feat f; int act; };
using Table = std::unordered_map<uint64_t, Counter<int>>;
void build_tables(const std::vector<DecRow>& rd, const std::vector<size_t>& use, Table tabs[4])
{
    for (int lv = 0; lv < 4; lv++) {
        Table m;
        for (size_t i : use) m[make_key(lv, rd[i].f)].add(rd[i].act);
        Table out;
        for (auto& kv : m) if (kv.second.total() >= MIN_COUNT[lv]) out.emplace(kv.first, std::move(kv.second));
        tabs[lv] = std::move(out);
    }
}
struct Eval { int64_t n = 0; double cov[4] = {}, any = 0, top1 = 0, top3 = 0, cls1 = 0; };
Eval evaluate(const Table tabs[4], const std::vector<DecRow>& rd, const std::vector<size_t>& held, const std::vector<Chunk>& keep)
{
    Eval e; e.n = (int64_t)held.size(); int64_t cov[4] = {}, anyc = 0, top1 = 0, top3 = 0, cls1 = 0;
    for (size_t i : held) {
        const DecRow& r = rd[i];
        for (int lv = 0; lv < 4; lv++) {
            auto c = tabs[lv].find(make_key(lv, r.f));
            if (c == tabs[lv].end()) continue;
            cov[lv]++; anyc++;
            const auto order = c->second.most_common(3);
            top1 += order[0].first == r.act;
            for (auto& o : order) if (o.first == r.act) { top3++; break; }
            cls1 += chunk_class(keep[order[0].first]) == chunk_class(keep[r.act]);
            break;
        }
    }
    const double n = (double)e.n;
    for (int i = 0; i < 4; i++) e.cov[i] = cov[i] / n;
    e.any = anyc / n;
    const double a = (double)(std::max<int64_t>)(1, anyc);
    e.top1 = top1 / a; e.top3 = top3 / a; e.cls1 = cls1 / a;
    return e;
}

// ---------------------------------------------------------------- the file
struct Buf {
    std::vector<uint8_t> d;
    void u8(uint64_t v) { d.push_back((uint8_t)v); }
    void u16(uint64_t v) { u8(v); u8(v >> 8); }
    void u32(uint64_t v) { u16(v); u16(v >> 16); }
    void u64(uint64_t v) { u32(v); u32(v >> 32); }
    void i32(int64_t v) { u32((uint32_t)(int32_t)v); }
    void f32(double v) { const float x = (float)v; uint32_t u; std::memcpy(&u, &x, 4); u32(u); }
    void bytes(const uint8_t* p, size_t n) { d.insert(d.end(), p, p + n); }
    void zeros(size_t n) { d.insert(d.end(), n, 0); }
};
bool unhex(const std::string& h, size_t n, uint8_t* out)
{
    if (h.size() != 2 * n) return false;
    for (size_t i = 0; i < n; i++) {
        int v = 0;
        for (int j = 0; j < 2; j++) {
            const char c = h[2 * i + j];
            const int x = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (x < 0) return false;
            v = v * 16 + x;
        }
        out[i] = (uint8_t)v;
    }
    return true;
}
bool write_file(const std::string& out, const std::vector<uint8_t>& data, std::string* why)
{
    const std::string part = out + ".part";
    FILE* f = std::fopen(part.c_str(), "wb");
    if (!f) { *why = "cannot write the ghost file"; return false; }
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size() && std::fflush(f) == 0;
    const bool closed = std::fclose(f) == 0;
    if (!ok || !closed) { std::remove(part.c_str()); *why = "the disk is full or not writable"; return false; }
#ifdef _WIN32
    if (!MoveFileExA(part.c_str(), out.c_str(), MOVEFILE_REPLACE_EXISTING)) { std::remove(part.c_str()); *why = "cannot replace the ghost file"; return false; }
#else
    if (std::rename(part.c_str(), out.c_str())) { std::remove(part.c_str()); *why = "cannot replace the ghost file"; return false; }
#endif
    return true;
}

}  // namespace

// ---------------------------------------------------------------- build (collect + build + write)
BuildResult build_files(const std::vector<std::string>& files, int character, const Options& o, const std::string& out, Progress* pr,
                        std::vector<uint8_t>* data_out)
{
    BuildResult res; res.out_path = out;
    Progress local_pr; if (!pr) pr = &local_pr;
    auto fail = [&](const std::string& w) { res.ok = false; res.why = w; pr->step = -1; return res; };
    auto cancelled = [&] { return pr->cancel.load(); };
    pr->step = 0; pr->done = 0; pr->total = (int)files.size();
    // load_recs
    std::vector<Rec> recs;
    for (const std::string& p : files) {
        if (cancelled()) return fail("cancelled");
        Rec r; std::string why;
        if (read_rec(p, &r, &why) && r.n >= 60 && r.has_act) recs.push_back(std::move(r));
        pr->done = pr->done + 1;
    }
    if (recs.empty()) return fail("no recordings");
    pr->step = 1;
    std::set<std::string> bset; for (const Rec& r : recs) bset.insert(r.build);
    const std::vector<std::string> builds(bset.begin(), bset.end());
    const MoveMap mm = move_map(recs, character);
    // decisions (collect, source "pad")
    struct Row { int ri, k; int64_t t; Chunk c; };
    std::vector<Row> rows; std::vector<int64_t> reac; int64_t ticks = 0, opp_side_dec = 0; std::set<int> vs_human;
    for (size_t ri = 0; ri < recs.size(); ri++) {
        if (cancelled()) return fail("cancelled");
        const Rec& rec = recs[ri];
        for (int k = 0; k < 4; k++) {
            if (rec.chr(k) != character || k >= (int)rec.slots.size()) continue;
            const int64_t ctl = rec.slots[k][1];
            const bool padsrc = ctl == 0 && k == rec.local;
            if (!padsrc) continue;
            Dec dec = pad_decisions(rec);
            if (o.strings) dec = strings(dec);
            for (int64_t v : rec.f[k].ok) ticks += v;
            for (auto& d : dec) rows.push_back(Row{ (int)ri, k, d.first, d.second });
            if (rec.opp_side) opp_side_dec += (int64_t)dec.size();
            bool vh = false;
            for (int j = 0; j < (std::min)(4, (int)rec.slots.size()); j++) vh |= rec.slots[j][1] == 0 && rec.team(j) != rec.team(k);
            if (vh) vs_human.insert((int)ri);
            std::vector<int64_t> dt; for (auto& d : dec) dt.push_back(d.first);
            const auto rs = reaction_samples(rec, k, mm, dt); reac.insert(reac.end(), rs.begin(), rs.end());
        }
    }
    if (rows.empty()) return fail("no decisions for this character");
    // actions: dedupe, cap 1024 (the rarest folded into their class's most common chunk)
    Counter<Chunk> cnt; for (const Row& r : rows) cnt.add(r.c);
    std::vector<Chunk> keep; for (auto& p : cnt.most_common(1024)) keep.push_back(p.first);
    std::map<int, Chunk> top_of_cls; for (const Chunk& c : keep) if (!top_of_cls.count(chunk_class(c))) top_of_cls[chunk_class(c)] = c;
    std::map<Chunk, int> idx; for (size_t i = 0; i < keep.size(); i++) idx[keep[i]] = (int)i;
    auto aid = [&](const Chunk& c) { auto i = idx.find(c); if (i != idx.end()) return i->second; auto t = top_of_cls.find(chunk_class(c)); return idx[t != top_of_cls.end() ? t->second : keep[0]]; };
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.ri != b.ri ? a.ri < b.ri : a.k != b.k ? a.k < b.k : a.t < b.t; });
    std::vector<DecRow> rd; std::map<std::pair<int, int>, int> prev_by;
    for (const Row& r : rows) {
        const Rec& rec = recs[r.ri]; const int64_t tt = (std::max<int64_t>)(0, r.t - 1);
        const int j = rec.opponent(r.k, tt);
        const Obs me = rec.obs(r.k, tt), op = j >= 0 ? rec.obs(j, tt) : Obs{ 0, 0, 0, 0, 0, 0, 0, -1 };
        const int64_t tm = rec.team(r.k);
        if (tm < 0 || tm > 1) return fail("a team number the builder does not know");   // Python: an index error
        const int64_t vg = rec.vg[tt][tm];
        auto pv = prev_by.find({ r.ri, r.k });
        const Feat f = features(mm, me, op, op, vg, pv == prev_by.end() ? -1 : pv->second);
        const int a = aid(r.c);
        rd.push_back(DecRow{ r.ri, r.k, r.t, f, a });
        prev_by[{ r.ri, r.k }] = chunk_class(keep[a]);
    }
    // the held-out check (build): the last recording when there are 3+, else every 5th block of 50
    pr->step = 2;
    if (cancelled()) return fail("cancelled");
    std::vector<size_t> held;
    if (o.eval) {
        std::set<int> rset; for (auto& r : rd) rset.insert(r.ri);
        if (rset.size() >= 3) { const int last = *rset.rbegin(); for (size_t i = 0; i < rd.size(); i++) if (rd[i].ri == last) held.push_back(i); }
        else for (size_t i = 0; i < rd.size(); i++) if ((i / 50) % 5 == 4) held.push_back(i);
    }
    std::vector<size_t> train, all;
    { std::set<size_t> hs(held.begin(), held.end()); for (size_t i = 0; i < rd.size(); i++) { all.push_back(i); if (!hs.count(i)) train.push_back(i); } }
    Table tabs[4];
    build_tables(rd, train, tabs);
    Eval ev; const bool have_ev = !held.empty();
    if (have_ev) ev = evaluate(tabs, rd, held, keep);
    if (o.eval && have_ev) build_tables(rd, all, tabs);
    int64_t hist[32] = {};
    for (int64_t d : reac) hist[(std::min<int64_t>)(31, d)]++;
    if (reac.empty()) hist[6] = 1;
    int64_t st[16] = {};
    if (have_ev) {
        for (int i = 0; i < 4; i++) st[i] = (int64_t)(1000 * ev.cov[i]);
        st[4] = (int64_t)(1000 * ev.any); st[5] = (int64_t)(1000 * (1 - ev.any));
        st[6] = (int64_t)(1000 * ev.top1); st[7] = (int64_t)(1000 * ev.top3); st[8] = (int64_t)(1000 * ev.cls1);
    }
    // the sequence layer (decision_context, ngram_tables, ngram_after_hit)
    std::vector<std::array<int64_t, 3>> ngram;
    if (o.ngram) {
        std::map<std::pair<int64_t, int64_t>, Counter<int64_t>> m; std::map<std::pair<int, int>, int64_t> lastact;
        for (const DecRow& r : rd) {
            const Rec& rec = recs[r.ri]; const int j = rec.opponent(r.k, (std::max<int64_t>)(0, r.t - 1));
            int64_t hit = 0;
            if (j >= 0) {
                const Fighter& F = rec.f[j];
                const int64_t t0 = (std::max<int64_t>)(0, r.t - NGRAM_HIT_WINDOW), t1 = (std::min<int64_t>)((int64_t)F.hp.size() - 1, r.t);
                hit = (t1 > t0 && F.ok[t0] && F.ok[t1] && F.hp[t1] < F.hp[t0]) ? 1 : 0;
                if (rec.has_combo && r.t > 0 && rec.combo[r.t - 1] > 0) hit = 1;
            }
            auto l = lastact.find({ r.ri, r.k });
            const int64_t prev = l == lastact.end() ? -1 : l->second;
            lastact[{ r.ri, r.k }] = r.act;
            if (prev < 0) continue;
            m[{ prev, hit }].add(r.act); m[{ prev, NGRAM_ANY }].add(r.act);
        }
        for (auto& [key, c] : m) {
            if (key.second != 1 || c.total() < NGRAM_MIN) continue;
            for (auto& p : c.items) ngram.push_back({ key.first, p.first, (std::min<int64_t>)(65535, p.second) });
        }
        std::sort(ngram.begin(), ngram.end());
    }
    // write
    pr->step = 2;
    Buf band;
    for (double v : DIST) band.f32(v);
    band.f32(H_LO); band.f32(H_HI); band.f32(A_FRONT); band.f32(A_SIDE);
    band.u16(HP_LOW); band.u16(HP_GAP); band.i32(VG0); band.i32(VG1); band.f32(AIR_Y);
    for (int v : MIN_COUNT) band.u8(v);
    band.zeros(8);
    Buf move; for (auto& [a, c] : mm) if (a >= 0 && c <= HIT) { move.u32((uint64_t)a); move.u8(c); move.zeros(3); }
    Buf actn;
    for (const Chunk& c : keep) {
        int64_t sum = 0; for (const Step& s : c) sum += s.n;
        actn.u8(c.size()); actn.u8(chunk_class(c)); actn.u16(sum);
        for (const Step& s : c) { actn.u16(s.b); actn.u8(s.d); actn.u8(s.m); actn.u8(s.n); actn.u8(0); }
        actn.zeros(6 * (MAX_STEPS - c.size()));
    }
    Buf keyb[4], choi; uint64_t nchoi = 0;
    for (int lv = 0; lv < 4; lv++) {
        std::vector<uint64_t> ks; for (auto& kv : tabs[lv]) ks.push_back(kv.first);
        std::sort(ks.begin(), ks.end());
        for (uint64_t key : ks) {
            const Counter<int>& c = tabs[lv].at(key); const auto top = c.most_common(16);
            keyb[lv].u64(key); keyb[lv].u32(nchoi); keyb[lv].u16(top.size()); keyb[lv].u16((std::min<int64_t>)(65535, c.total()));
            for (auto& p : top) { choi.u16(p.first); choi.u16((std::min<int64_t>)(65535, p.second)); nchoi++; }
        }
    }
    Buf reacb; for (int64_t h : hist) reacb.u16((std::min<int64_t>)(65535, h));
    Buf levl; for (const LevelRow& l : LEVELS) { levl.u16(pyround(l.temp * 100)); levl.u8(l.delay_add); levl.u8(l.delay_mode); levl.u16(l.mistakes); levl.u8(l.punish); levl.u8(0); }
    Buf stat; for (int64_t v : st) stat.u16((std::max<int64_t>)(0, (std::min<int64_t>)(65535, v)));
    Buf ngrm; for (auto& g : ngram) { ngrm.u16(g[0]); ngrm.u16(g[1]); ngrm.u16(g[2]); ngrm.u16(0); }
    // header flags, created time
    const int hflags = (o.house ? 1 : 0) | (o.share ? 2 : 0) | (o.credit ? 4 : 0);
    int64_t created = o.created;
    if (created < 0) {
        const char* sde = std::getenv("SOURCE_DATE_EPOCH");
        bool dig = sde && *sde; if (dig) for (const char* p = sde; *p; p++) dig &= *p >= '0' && *p <= '9';
        if (dig) created = std::strtoll(sde, nullptr, 10);
        else { const int64_t t = (int64_t)std::time(nullptr); created = (hflags & 2) ? t - t % 86400 : t; }
    }
    Buf idnt;
    if (o.format == 2) {
        uint8_t gid[16] = {}, parent[32] = {}, cre[8] = {};
        if (!o.ghost_id.empty()) { if (!unhex(o.ghost_id, 16, gid)) return fail("idnt: the ghost id is 32 hex digits"); }
        else { std::random_device rdv; for (uint8_t& b : gid) b = (uint8_t)(rdv() & 0xFF); }
        if (!o.parent.empty() && !unhex(o.parent, 32, parent)) return fail("idnt: the parent is 64 hex digits");
        if (!o.creator.empty() && !unhex(o.creator, 8, cre)) return fail("idnt: the creator is 16 hex digits");
        bool pz = true; for (uint8_t b : parent) pz &= b == 0;
        if (o.ghost_version < 1 || o.ghost_version > 65535) return fail("idnt: the ghost version is 1..65535");
        if ((o.ghost_version == 1) != pz) return fail("idnt: version 1 has no parent; a later version must name its parent body SHA-256");
        const int flags = (o.in_game ? I_IN_GAME : I_OWNER_TOOL) | (opp_side_dec ? I_OPPONENT_SIDE : 0);
        const int64_t mix = pyround(255.0 * (double)vs_human.size() / (double)(std::max<size_t>)(1, recs.size()));
        const int64_t day = (std::max<int64_t>)(0, (std::min<int64_t>)(65535, floordiv(created - DAY0, 86400)));
        idnt.u16(1); idnt.u16(o.ghost_version); idnt.bytes(gid, 16); idnt.bytes(parent, 32); idnt.bytes(cre, 8);
        idnt.u16(o.avatar_char < 0 ? character : o.avatar_char); idnt.u16(o.avatar_costume); idnt.u8(flags & 0x1F);
        idnt.u8((std::max<int64_t>)(0, (std::min<int64_t>)(255, mix))); idnt.u16(day);
        idnt.zeros(96 - idnt.d.size());
    }
    std::vector<std::pair<std::string, const Buf*>> secs = { { "BAND", &band }, { "MOVE", &move }, { "ACTN", &actn }, { "KEY0", &keyb[0] }, { "KEY1", &keyb[1] },
        { "KEY2", &keyb[2] }, { "KEY3", &keyb[3] }, { "CHOI", &choi }, { "REAC", &reacb }, { "LEVL", &levl }, { "STAT", &stat } };
    if (!ngram.empty()) secs.push_back({ "ngrm", &ngrm });
    if (o.format == 2) secs.push_back({ "idnt", &idnt });
    Buf body; body.u16(secs.size()); body.u16(0);
    uint64_t off = 4 + 12 * secs.size(), run = 0;
    for (auto& s : secs) { body.bytes((const uint8_t*)s.first.data(), 4); body.u32(off + run); body.u32(s.second->d.size()); run += s.second->d.size(); }
    for (auto& s : secs) body.bytes(s.second->d.data(), s.second->d.size());
    std::string alias = o.alias.empty() ? "anonymous" : o.alias;
    if (alias.size() > 31) alias.resize(31);
    Buf h;
    h.bytes((const uint8_t*)"JGHOST\r\n", 8);
    h.u16(o.format == 2 ? 2 : VERSION); h.u16(HEADER); h.u32(jgh::kGameplayId); h.u32(jgh::kSchemaId); h.u16(MASK_ALL); h.u16(character);
    h.u16(0xFFFF); h.u16(0xFFFF); h.u8(o.level); h.u8(hflags); h.u16(0);
    h.bytes((const uint8_t*)alias.data(), alias.size()); h.zeros(32 - alias.size());
    h.u64((uint64_t)created); h.u32(recs.size()); h.u32((uint64_t)ticks); h.u32(body.d.size());
    const jpsm::Digest dg = jpsm::sha256(body.d.data(), body.d.size());
    h.bytes(dg.data(), 32);
    h.u32(builds.empty() ? 0 : (uint32_t)std::strtoul(builds[0].c_str(), nullptr, 16));
    h.zeros(40);
    std::vector<uint8_t> data = h.d; data.insert(data.end(), body.d.begin(), body.d.end());
    if (data.size() > (4u << 20)) return fail("ghost over 4 MB");
    if (cancelled()) return fail("cancelled");
    {   // the builder's own output must load (the same loader the fight uses)
        jgh::Ghost g; std::string why;
        if (!jgh::load(data.data(), data.size(), &g, &why, jgh::kGameplayId, character)) return fail("the new ghost does not load: " + why);
    }
    if (!out.empty() && !write_file(out, data, &res.why)) { pr->step = -1; return res; }
    if (data_out) *data_out = std::move(data);
    res.ok = true; res.matches = (uint32_t)recs.size();
    res.coverage = have_ev ? ev.any : 0; res.top1 = have_ev ? ev.top1 : 0; res.cpu_fill = have_ev ? 1 - ev.any : 0;
    pr->step = 3;
    return res;
}

std::vector<std::string> pick_files(const std::vector<jgp::RecInfo>& recs, const jgp::Selection& sel, int character)
{
    (void)sel;   // v1: all of the player's own recordings of this character (the filters are the next version)
    std::vector<std::string> out;
    for (const jgp::RecInfo& r : recs) if (r.own_side() && r.my_char() == character && !r.file.empty()) out.push_back(r.file);
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return jgp::file_base(a) < jgp::file_base(b); });
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

BuildResult build(const std::vector<jgp::RecInfo>& recs, const jgp::Selection& sel, const jgp::Profile& prof, int character,
                  const std::string& out_path, Progress* pr, const Options& o0)
{
    Options o = o0;
    if (jgh::alias_ok(prof.name)) o.alias = prof.name;
    if (prof.icon_char >= 0) { o.avatar_char = prof.icon_char; o.avatar_costume = prof.icon_costume; }
    const std::vector<std::string> files = pick_files(recs, sel, character);
    if (files.empty()) { BuildResult r; r.why = "no recordings of this character"; r.out_path = out_path; if (pr) pr->step = -1; return r; }
    return build_files(files, character, o, out_path, pr);
}
BuildResult build(const std::vector<jgp::RecInfo>& recs, const jgp::Selection& sel, const jgp::Profile& prof, int character,
                  const std::string& out_path, Progress* pr)
{
    return build(recs, sel, prof, character, out_path, pr, Options());
}

bool Job::start(std::vector<jgp::RecInfo> recs, jgp::Selection sel, jgp::Profile prof, int character, std::string out_path, Options o)
{
    if (started_) return false;
    started_ = true; run_ = true;
    th_ = std::thread([this, recs = std::move(recs), sel = std::move(sel), prof = std::move(prof), character, out_path = std::move(out_path), o]() {
        const BuildResult r = build(recs, sel, prof, character, out_path, &pr_, o);
        { std::lock_guard<std::mutex> lk(mu_); res_ = r; }
        run_ = false;
    });
    return true;
}

}  // namespace jgb

#ifdef JSP_GHOST_BUILD_MAIN
// Host command line for the parity test: the same switches as `ghost_build.py build --source pad`.
//   jsp_ghost_build --char N --out FILE [--alias A] [--level L] [--format 1|2] [--ghost-id HEX] [--ghost-version N] [--parent HEX]
//                   [--avatar-char N] [--avatar-costume N] [--created T] [--owner-tool] [--no-eval] [--no-strings] [--no-ngram] REC.csv ...
//   jsp_ghost_build --scan REC.csv ...     (scan_headers: one line per own-side recording)
//   jsp_ghost_build --pick --char N [--out FILE] REC.csv ...   (scan_headers + build(), as the game calls it, with --created / --ghost-id)
int main(int argc, char** argv)
{
    jgb::Options o; int ch = -1; std::string out; std::vector<std::string> files; bool scan = false, pick = false, job = false, cancel = false;
    o.format = 1; o.in_game = false;   // the Python defaults
    for (int i = 1; i < argc; i++) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--char") ch = std::atoi(next().c_str());
        else if (a == "--out") out = next();
        else if (a == "--alias") o.alias = next();
        else if (a == "--level") o.level = std::atoi(next().c_str());
        else if (a == "--format") o.format = std::atoi(next().c_str());
        else if (a == "--ghost-id") o.ghost_id = next();
        else if (a == "--ghost-version") o.ghost_version = std::atoi(next().c_str());
        else if (a == "--parent") o.parent = next();
        else if (a == "--creator") o.creator = next();
        else if (a == "--avatar-char") o.avatar_char = std::atoi(next().c_str());
        else if (a == "--avatar-costume") o.avatar_costume = std::atoi(next().c_str());
        else if (a == "--created") o.created = std::strtoll(next().c_str(), nullptr, 10);
        else if (a == "--in-game") o.in_game = true;
        else if (a == "--no-eval") o.eval = false;
        else if (a == "--no-strings") o.strings = false;
        else if (a == "--no-ngram") o.ngram = false;
        else if (a == "--scan") scan = true;
        else if (a == "--pick") pick = true;
        else if (a == "--job") job = true;          // on the worker thread (jgb::Job), polling its Progress
        else if (a == "--cancel") cancel = true;    // cancel before the first file
        else files.push_back(a);
    }
    if (scan) {
        for (const jgp::RecInfo& r : jgp::scan_headers(files))
            std::printf("%s day %u char %d local %d stage %d secs %d online %d vs_human %d tag %s\n", jgp::file_base(r.file).c_str(), r.day, r.my_char(), r.local,
                        r.stage, r.secs, r.online ? 1 : 0, r.vs_human ? 1 : 0, r.tag.empty() ? "-" : r.tag.c_str());
        return 0;
    }
    jgb::Progress pr; jgb::BuildResult r;
    if (job) {
        jgb::Job j; jgp::Profile prof; prof.name = o.alias;
        o.format = 2; o.in_game = true;
        if (cancel) j.cancel();   // before start: deterministic (the build sees it at its first check)
        if (!j.start(jgp::scan_headers(files), jgp::Selection(), prof, ch, out, o) || j.start({}, {}, {}, ch, out, o)) { std::fprintf(stderr, "job start\n"); return 1; }
        int seen = 0, polls = 0;
        while (j.running()) { const int s = j.progress().step.load(); if (s >= 0 && s < 4) seen |= 1 << s; polls++; std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
        j.join();
        r = j.result();
        if (!r.ok) { std::fprintf(stderr, "build failed: %s\n", r.why.c_str()); return 2; }
        std::printf("job built %s: %u matches, final step %d, steps seen mask %d, polls %d\n", jgp::file_base(out).c_str(), r.matches, j.progress().step.load(), seen, polls);
        return 0;
    }
    if (cancel) pr.cancel = true;
    if (pick) {
        jgp::Profile prof; prof.name = o.alias;
        o.format = 2; o.in_game = true;
        r = jgb::build(jgp::scan_headers(files), jgp::Selection(), prof, ch, out, &pr, o);
    } else r = jgb::build_files(files, ch, o, out, &pr);
    if (!r.ok) { std::fprintf(stderr, "build failed: %s\n", r.why.c_str()); return 1; }
    std::printf("built %s: %u matches, covers %.3f, top1 %.3f, progress step %d (%d of %d files)\n", jgp::file_base(out).c_str(), r.matches, r.coverage, r.top1,
                pr.step.load(), pr.done.load(), pr.total.load());
    return 0;
}
#endif
