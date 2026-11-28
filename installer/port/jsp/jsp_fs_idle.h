// jsp_fs_idle.h -- FIX (test14, rollback determinism): the pure rules of the sound barrier's idle test (fs_wait / fs_look in jsp_net_game.cpp),
// host-tested (installer/tools/fs_idle_test.sh). No OS, runtime or game headers.
//
// The barrier waits, at every tick boundary, until the sound library's file threads ("CRI FS ...") sit in their idle wait and no SPU job runs. The idle wait
// is the CRI event wait: func_004D3CE4 locks the event's lwmutex, calls sys_lwcond_wait at lr 0x004D3D4C (r3 = the event, whose first 8 bytes are the
// lwcond) only if the event's flag (+0x14) is 0, then clears the flag. The event set (func_004D3E64) locks the same lwmutex, calls sys_lwcond_signal_all
// (lr 0x004D3EBC, the title's only lwcond signal site), sets the flag to 1 and unlocks. In the toolkit, sys_lwcond_wait is a poll (release, Sleep(1), take
// back) and the signal wakes nobody, so a thread in the wait can already have a request posted for up to 1-2 ms: the old test ("in the wait", two looks
// nanoseconds apart) passes then ("leaky").
//
// Exact test (JSP_NET_FS_EXACT, default 1): toolkit patch 7950 counts the signals per lwcond and records, per thread, the counter it entered its wait with
// (under the lwmutex, after the flag check); patch 7951 counts SPU job starts; the port also reads the event's flag word (Thr::flag, when that guest page is
// readable). A file thread in its wait is "posted" when:
//  - its event's flag is set (a request waits; this also catches a flag that a rollback restore wrote back with no signal), or
//  - its lwcond had a signal since its entry, unless the flag is known to be 0 and another file thread on the same lwcond entered its wait after that
//    signal (the four "CRI FS File Access" threads may share one event: signal_all wakes them all, one takes the flag, the others go back to sleep; a
//    sibling's entry after the signal, under the lock, proves the set was complete and its request was taken). Without the flag word only the counter rule
//    applies (stricter).
// After a restore the port bumps every file thread's lwcond counter (ps3_lwcond_bump), so each thread counts as posted until it went through the flag check
// again. A pass needs two looks with no thread posted and the SPU job counter and every file thread's signal counter unchanged between them. The exact test
// is the old test plus conditions, so it never passes where the old one would not; it can only wait longer, and the caller's 500 ms timeout stays.
// Stale records are safe: a thread that just re-entered the wait still shows its previous entry for a few nanoseconds; any signal since then makes the
// record differ (a retry), and with no signal since then nothing is posted (the flag was 0 at the check).
//
// The middle wait (JSP_NET_FS_MID): with 2 server cycles per tick the boundary ran W1 cycle-1 W2, audio, W3 cycle-2 W4. Between W2 and W3 only the host
// audio target and the audio wait run (the mix thread reads the port ring and writes the read index; no guest work, no notify queue); W3 runs the full test
// before cycle 2, so W2 is skipped (default: skipped when the exact test is on, kept when it is off, where it is a second leaky look).
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace jfi {

constexpr uint32_t kCriWaitLr = 0x004D3D4Cu;   // the CRI event wait's call to the sys_lwcond_wait stub (func_00734110)
constexpr uint32_t kCriEventFlag = 0x14u;      // the CRI event's flag word (offset from the event = the lwcond the wait passes)
constexpr int kMaxFs = 16;
constexpr int kWakeRing = 16;                  // signalled-wake times the toolkit keeps per thread (patch 7950 PS3_LWC_RING)

// One file thread at one look: the HLE census marker (innermost entry), the patch 7950 wait record and the event's flag word.
struct Thr {
    bool alive = false;
    uint32_t kind = 0, lr = 0, obj = 0;     // marker: kind 0 = outside any HLE call; obj = r3 at entry (the lwcond for sys_lwcond_wait)
    bool rec = false;                       // a wait record exists (the thread entered sys_lwcond_wait at least once)
    uint32_t rec_ea = 0, rec_seq = 0;       // lwcond of the latest entry, its signal counter then
    uint32_t sig_now = 0;                   // that lwcond's counter at this look
    bool flag_known = false;                // the event's flag word was read (in the wait at kCriWaitLr, guest page readable)
    uint32_t flag = 0;                      // its value
};
struct Look {
    uint32_t spu_push = 0;                  // patch 7951: SPU jobs started so far (read first)
    uint32_t spu_chain = 0, spu_jq = 0, spu_js = 0;   // jsp_snapshot_spu_busy_parts: chain jobs in flight, HLE queue, the game's job server
    bool threads = false;                   // false = the look stopped at the SPU part (busy) and read no thread
    int n = 0;
    Thr t[kMaxFs];
};

enum class Cause : uint8_t { None = 0, SpuChain, SpuJq, SpuJobServer, NotInWait, Posted, SpuPushMoved, SigMoved, Timeout, kCount };
inline const char* cause_name(Cause c)
{
    switch (c) {
        case Cause::None: return "idle";
        case Cause::SpuChain: return "spu-chain";
        case Cause::SpuJq: return "spu-queue";
        case Cause::SpuJobServer: return "job-server";
        case Cause::NotInWait: return "busy";
        case Cause::Posted: return "posted";
        case Cause::SpuPushMoved: return "spu-start";
        case Cause::SigMoved: return "signal";
        case Cause::Timeout: return "timeout";
        default: return "?";
    }
}
struct Verdict { Cause cause = Cause::None; int thr = -1; uint32_t kind = 0, lr = 0; };

inline bool spu_busy(const Look& l) { return l.spu_chain + l.spu_jq + l.spu_js != 0; }
inline bool in_wait(const Thr& t) { return t.kind != 0 && t.lr == kCriWaitLr; }
// thread i of look l, in its wait: is a request posted for it? (the rules in the header comment)
inline bool posted(const Look& l, int i)
{
    const Thr& t = l.t[i];
    if (!t.rec || t.rec_ea != t.obj) return true;                // no record for the lwcond the marker shows: stricter
    if (t.flag_known && t.flag != 0) return true;                // a request waits on the event (also one a restore wrote back)
    if (t.sig_now == t.rec_seq) return false;                    // no signal since the entry
    if (!t.flag_known) return true;
    for (int j = 0; j < l.n; j++)                                // a sibling on the same lwcond entered after the latest signal: that set is complete and taken
        if (j != i && l.t[j].alive && l.t[j].rec && l.t[j].rec_ea == t.rec_ea && l.t[j].rec_seq == t.sig_now) return false;
    return true;
}

// One look. Leaky = the old test (SPU idle, every live file thread in the wait). Exact adds "nothing posted".
inline Verdict judge(const Look& l, bool exact)
{
    Verdict v;
    if (l.spu_chain) { v.cause = Cause::SpuChain; return v; }
    if (l.spu_jq) { v.cause = Cause::SpuJq; return v; }
    if (l.spu_js) { v.cause = Cause::SpuJobServer; return v; }
    for (int i = 0; i < l.n; i++) {
        const Thr& t = l.t[i];
        if (!t.alive) continue;
        if (!in_wait(t)) { v.cause = Cause::NotInWait; v.thr = i; v.kind = t.kind; v.lr = t.lr; return v; }
        if (exact && posted(l, i)) { v.cause = Cause::Posted; v.thr = i; v.kind = t.kind; v.lr = t.lr; return v; }
    }
    return v;
}
// Two looks in a row (a then b). Pass = both idle; exact also needs no SPU job start and no signal on a file thread's lwcond between them.
inline Verdict judge_pair(const Look& a, const Look& b, bool exact)
{
    Verdict v = judge(a, exact);
    if (v.cause != Cause::None) return v;
    v = judge(b, exact);
    if (v.cause != Cause::None || !exact) return v;
    if (a.spu_push != b.spu_push) { v.cause = Cause::SpuPushMoved; return v; }
    for (int i = 0; i < a.n && i < b.n; i++)
        if (a.t[i].alive && b.t[i].alive && a.t[i].sig_now != b.t[i].sig_now) { v.cause = Cause::SigMoved; v.thr = i; return v; }
    return v;
}
// At a pass: live file threads that sat in the wait with a request already posted (only the leaky test passes so; the exact one never does).
inline bool posted_at(const Look& b, int i) { return b.threads && i < b.n && b.t[i].alive && in_wait(b.t[i]) && posted(b, i); }
inline int pending_at_pass(const Look& b)
{
    int n = 0;
    for (int i = 0; i < b.n; i++) if (posted_at(b, i)) n++;
    return n;
}

// Which file threads share an lwcond (from their wait records): "10,11,12,13 @0x00ABCDE0; 14 @0x00ABCE40" (nothing for a thread with no record).
inline std::string lwcond_groups(const uint32_t* tids, const uint32_t* rec_ea, int n)
{
    std::string s; bool done[kMaxFs] = {};
    char b[48];
    for (int i = 0; i < n && i < kMaxFs; i++) {
        if (done[i] || !rec_ea[i]) continue;
        if (!s.empty()) s += "; ";
        bool first = true;
        for (int j = i; j < n && j < kMaxFs; j++)
            if (!done[j] && rec_ea[j] == rec_ea[i]) { done[j] = true; std::snprintf(b, sizeof b, "%s%u", first ? "" : ",", tids[j]); s += b; first = false; }
        std::snprintf(b, sizeof b, " @0x%08X", rec_ea[i]); s += b;
    }
    return s.empty() ? std::string("(no wait records)") : s;
}

// ---- the wait loop ---------------------------------------------------------------------------------------------------------------------------------------------
// fs_wait's loop: look, and on an idle look a second one right after (between: `between`, a YieldProcessor in the port); stop at a pass or after
// timeout_ms (the 500 ms bound: the barrier never waits forever, whichever test). look(Look*) fills a look, now_ms() is a clock, idle(spins) runs between
// refused tries (Sleep(0) and the session poll in the port). Returns the last refused verdict (cause None = the first pair passed); b = the passing look.
// held_ms[i] (optional) gets the time each file thread was the cause of a refused look with "posted" (Posted or SigMoved): the posted time per thread.
template<class LookF, class NowF, class BetweenF, class IdleF>
Verdict run_wait(LookF look, NowF now_ms, BetweenF between, IdleF idle, bool exact, double timeout_ms, Look& a, Look& b, bool* timed_out,
                 double* held_ms = nullptr)
{
    const double t0 = now_ms();
    double prev = t0;
    Verdict last;
    *timed_out = false;
    for (int spins = 0;; spins++) {
        look(&a);
        Verdict v = judge(a, exact);
        if (v.cause == Cause::None) { between(); look(&b); v = judge_pair(a, b, exact); if (v.cause == Cause::None) return last; }
        last = v;
        const double now = now_ms();
        if (held_ms && v.thr >= 0 && v.thr < kMaxFs && (v.cause == Cause::Posted || v.cause == Cause::SigMoved)) held_ms[v.thr] += now - prev;
        prev = now;
        if (now - t0 > timeout_ms) { *timed_out = true; return last; }
        idle(spins);
    }
}

// ---- late pickups ----------------------------------------------------------------------------------------------------------------------------------------------
// A pickup = a file thread leaves its wait with a signal (patch 7950's signalled wake; poll wakes do not count) within `window` (2 ms) after a pass.
// The mark is taken at the pass; check_pickups runs later (the next fs_wait, at the latest one tick later, or the match end) with each thread's signalled-wake
// count and the clocks of its latest kWakeRing signalled wakes, newest first. pending = the thread was "posted" at the pass (the escape the exact test closes);
// the others were posted after the pass (new work, not an escape). More than kWakeRing wakes since the mark: the older ones are counted as lost.
struct PassMark {
    bool valid = false;
    int64_t t = 0;
    int n = 0;
    uint32_t woke[kMaxFs] = {};
    bool pend[kMaxFs] = {};
};
struct Pickups { uint64_t late = 0, late_pending = 0, lost = 0; };
inline void mark_pass(PassMark& m, int64_t now, const Look& b, const uint32_t* woke_sig, int n)
{
    m.valid = true; m.t = now; m.n = n < kMaxFs ? n : kMaxFs;
    for (int i = 0; i < m.n; i++) { m.woke[i] = woke_sig[i]; m.pend[i] = posted_at(b, i); }
}
// woke_sig[i] = thread i's signalled wakes so far; ring[i][0..nring[i]) = the clocks of its latest ones, newest first.
inline void check_pickups(PassMark& m, Pickups& p, const uint32_t* woke_sig, const int64_t (*ring)[kWakeRing], const int* nring, int n, int64_t window)
{
    if (!m.valid) return;
    for (int i = 0; i < m.n && i < n; i++) {
        const uint32_t d = woke_sig[i] - m.woke[i];
        if (!d) continue;
        const uint32_t k = d < (uint32_t)nring[i] ? d : (uint32_t)nring[i];
        if (d > k) p.lost += d - k;
        for (uint32_t j = 0; j < k; j++)
            if (ring[i][j] >= m.t && ring[i][j] - m.t <= window) { p.late++; if (m.pend[i]) p.late_pending++; }
    }
    m.valid = false;
}

// ---- per-match statistics: what held each wait ------------------------------------------------------------------------------------------------------------------
// Each wait is filed under the cause of its last refused look (the condition that held it last), or "idle" when its first pair passed. held_ms is the time
// each thread held waits as "posted" over all looks (run_wait's held_ms), the A/B number for the exact test's cost per thread.
struct ThrStat { uint64_t busy = 0, posted = 0; double busy_ms = 0, posted_ms = 0, held_ms = 0, worst_ms = 0; uint32_t worst_kind = 0, worst_lr = 0; };
struct Stats {
    uint64_t n[(int)Cause::kCount] = {};
    double ms[(int)Cause::kCount] = {};
    ThrStat thr[kMaxFs];
    uint64_t pending_passes = 0, pending_threads = 0;   // passes with a thread "posted" (leaky test only), and those threads
    uint64_t mid_skipped = 0;                           // middle waits skipped (JSP_NET_FS_MID=0)
    uint64_t restores = 0;                              // rollback restores that bumped the file threads' lwconds
    Pickups pick;
    void add(const Verdict& last, bool timed_out, double wait_ms, const double* held_ms = nullptr)
    {
        const Cause c = timed_out ? Cause::Timeout : last.cause;
        n[(int)c]++; ms[(int)c] += wait_ms;
        if (held_ms) for (int i = 0; i < kMaxFs; i++) thr[i].held_ms += held_ms[i];
        if (last.thr >= 0 && last.thr < kMaxFs) {
            ThrStat& s = thr[last.thr];
            if (last.cause == Cause::NotInWait) { s.busy++; s.busy_ms += wait_ms; }
            else if (last.cause == Cause::Posted || last.cause == Cause::SigMoved) { s.posted++; s.posted_ms += wait_ms; }
            if (wait_ms > s.worst_ms) { s.worst_ms = wait_ms; s.worst_kind = last.kind; s.worst_lr = last.lr; }
        }
    }
    // One summary line (without the "[net] " prefix). tids[i] = guest thread id of file thread i.
    std::string line(const uint32_t* tids, int nthr) const
    {
        std::string s = "file thread waits by cause:";
        char b[200];
        for (int c = 0; c < (int)Cause::kCount; c++) {
            if (!n[c]) continue;
            std::snprintf(b, sizeof b, " %s %llu/%.1f ms", cause_name((Cause)c), (unsigned long long)n[c], ms[c]); s += b;
        }
        for (int i = 0; i < nthr && i < kMaxFs; i++) {
            const ThrStat& t = thr[i];
            if (!t.busy && !t.posted && t.held_ms <= 0) continue;
            std::snprintf(b, sizeof b, "; tid %u busy %llu/%.1f ms posted %llu/%.1f ms held as posted %.1f ms worst %.1f ms (kind %u lr 0x%08X)", tids ? tids[i] : (uint32_t)i,
                          (unsigned long long)t.busy, t.busy_ms, (unsigned long long)t.posted, t.posted_ms, t.held_ms, t.worst_ms, t.worst_kind, t.worst_lr);
            s += b;
        }
        std::snprintf(b, sizeof b, "; passes with a request already posted %llu (%llu threads); late pickups %llu (%llu posted before the pass, %llu not seen); middle waits skipped %llu; restores %llu",
                      (unsigned long long)pending_passes, (unsigned long long)pending_threads, (unsigned long long)pick.late,
                      (unsigned long long)pick.late_pending, (unsigned long long)pick.lost, (unsigned long long)mid_skipped, (unsigned long long)restores);
        s += b;
        return s;
    }
};

// ---- switches -------------------------------------------------------------------------------------------------------------------------------------------------
struct Mode { bool exact = true, mid = false; };
// exact_s / mid_s: the setting values (nullptr or "" = unset). JSP_NET_FS_EXACT: "0" = the old (leaky) test, else exact. JSP_NET_FS_MID: "0" skips the
// middle wait, "1" keeps it, unset = keep it only with the leaky test (there it is a second look).
inline Mode resolve(const char* exact_s, const char* mid_s)
{
    Mode m;
    m.exact = !(exact_s && exact_s[0] == '0');
    if (mid_s && (mid_s[0] == '0' || mid_s[0] == '1')) m.mid = mid_s[0] == '1';
    else m.mid = !m.exact;
    return m;
}
// Server cycle k of `parts` (1-based; cycle `parts` is the one after the tick's last audio part): does the file wait AFTER it run?
// The wait before every cycle always runs, and so does the one after the last cycle (reads the cycle started are done before the tick).
inline bool wait_after_cycle(int k, int parts, bool mid) { return k >= parts || mid; }

// Switch agreement: the barrier's switches change when the CRI threads' work lands relative to the ticks, so two PCs must use the same ones. Folded into
// the rollback build word both sides compare (BuildMismatch, the version message): the defaults (exact, middle wait skipped, no lwcond wake, 2 server cycles
// per tick) leave the word as it is; any other set gives a different word, and two PCs with the same set still match.
constexpr int kCriPerTickDefault = 2;
inline bool barrier_default(const Mode& m, bool wake, int cri_per_tick) { return m.exact && !m.mid && !wake && cri_per_tick == kCriPerTickDefault; }
inline uint32_t fold_build(uint32_t build, const Mode& m, bool wake, int cri_per_tick)
{
    if (barrier_default(m, wake, cri_per_tick)) return build;
    const uint32_t bits = (m.exact ? 1u : 0u) | (m.mid ? 2u : 0u) | (wake ? 4u : 0u) | ((uint32_t)(cri_per_tick & 0xFF) << 8);
    uint64_t h = 0xCBF29CE484222325ull;   // FNV-1a over the build word and the switch bits
    for (int i = 0; i < 4; i++) { h ^= (build >> (8 * i)) & 0xFFu; h *= 0x100000001B3ull; }
    for (int i = 0; i < 4; i++) { h ^= (bits >> (8 * i)) & 0xFFu; h *= 0x100000001B3ull; }
    uint32_t out = (uint32_t)(h ^ (h >> 32));
    if (out == build) out ^= 0x5A5A5A5Au;
    return out;
}
// "exact 1, middle wait 0, lwcond wake 0, CRI cycles per tick 2" (the log line and the match report)
inline std::string switch_text(const Mode& m, bool wake, int cri_per_tick)
{
    char b[120];
    std::snprintf(b, sizeof b, "JSP_NET_FS_EXACT=%d JSP_NET_FS_MID=%d PS3_LWCOND_WAKE=%d JSP_NET_CRI_PER_TICK=%d%s", m.exact ? 1 : 0, m.mid ? 1 : 0, wake ? 1 : 0,
                  cri_per_tick, barrier_default(m, wake, cri_per_tick) ? " (defaults)" : "");
    return b;
}

}  // namespace jfi
