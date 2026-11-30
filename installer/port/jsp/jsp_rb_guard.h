// jsp_rb_guard.h -- FIX (test13, rollback guards): the pure rules behind four guards of jsp_net_game.cpp, host-tested (installer/tools/rb_guard_test.sh).
// No OS, runtime or game headers.
//
//   1. NULL-call loop (JSP_NET_NULLCALL_GUARD): a guest thread that makes kNullCallsPerTick NULL indirect calls between two tick boundaries is looping on garbage
//      (room 34: a job worker called through a rewound job queue forever, the toolkit's guard returns from every such call, and the commit gate then waited its 15 s
//      budget on a worker that never parks). NcThread is one thread's counter (thread-local in the port); nc_count says when the count reaches the limit, once per epoch.
//      FIX (test15): nc_kind also names "bad" targets (a small integer such as 0x0000000F, a misaligned address), skipped and counted the same way.
//   2. Desync first: when one batch of session events holds a Desync and a Disconnected (the PC that found the split leaves right after it), the Desync is handled
//      first, so the log and the report name it (room 38: the PC that split saw only "Connection lost").
//   3. Helper-thread register write-back: why one was skipped (the log line of every skip).
//   4. Loader boundary wait (JSP_NET_LOADER_WAIT, on by default since test16): the bounded wait for the file loader thread at its idle site, with an off switch for the match after
//      kLoaderMissesOff timeouts in a row (a loader that never goes idle at a boundary must not cost every tick its timeout). FIX (test16 review): one budget per
//      main-loop iteration (kLoaderTickBudgetMs), and the wait stops on a session failure or a closing window.
//   5. Switch agreement (test16 review): JSP_NET_LOADER_WAIT and JSP_SNAPSHOT_SITE_IDLE folded into the build word.
#pragma once
#include <algorithm>
#include <cstdint>

namespace jrg {

// ---- 1. NULL-call loop ------------------------------------------------------------------------------------------------------------------------------------------
constexpr uint32_t kNullCallsPerTick = 32;   // a healthy match makes none (12 field logs: NULL calls only after the room-34 rollback)
struct NcThread { uint32_t epoch = 0xFFFFFFFFu, n = 0; };
// One NULL call by this thread during boundary epoch `epoch`. True exactly once per epoch: on the call that reaches `limit` (the caller raises its flag then).
inline bool nc_count(NcThread& t, uint32_t epoch, uint32_t limit = kNullCallsPerTick)
{
    if (t.epoch != epoch) { t.epoch = epoch; t.n = 0; }
    return ++t.n == limit;
}
// FIX (test15, t15-e 2v2 host crash): after a rollback replay the CRI FS thread (tid 15, lr 0x004D435C) looped on an indirect call to 0x0000000F, a small integer
// read from a broken object. That is not 0, so the counter above never saw it, and the toolkit's own stuck-loop guard (ppu_loader.cpp: 2000 calls in a row to one
// unresolved target) called exit(3): a crash to the desktop instead of a clean match end. nc_kind() sorts a target: Null (0), Bad (a target that can never be a
// PPU function entry, which the toolkit would only send to its unresolved / "stuck calling" path) or None (anything else: today's path, untouched).
// Bad = nonzero below the game's code segment (kCodeLow: game .text starts at 0x10000), or misaligned (no PPU entry is), except in the mapped data range
// [kDataLo, kDataHi), which the toolkit already turns into a no-op with r3 = 0 before its stuck counter (that answer must stay). 0x40000000 and above stays None
// (the HLE inject area holds registered sentinels). While a match runs the port skips a Bad call (r3 untouched, as the toolkit's unresolved path leaves it) and
// counts it like a NULL call, so the clean "NULL-call loop" end comes and the toolkit's exit(3) never can.
enum class NcKind { None, Null, Bad };
constexpr uint32_t kCodeLow = 0x10000u, kDataLo = 0x10000000u, kDataHi = 0x30000000u;
inline NcKind nc_kind(uint32_t t)
{
    if (t == 0) return NcKind::Null;
    if (t < kCodeLow) return NcKind::Bad;
    if ((t & 3u) && !(t >= kDataLo && t < kDataHi)) return NcKind::Bad;
    return NcKind::None;
}
// The hot-path prefilter (one compare and one test per indirect call): false for every aligned target at or above kCodeLow, so nc_kind() runs only on suspects.
inline bool nc_suspect(uint32_t t) { return t < kCodeLow || (t & 3u) != 0; }

// ---- 2. Desync first --------------------------------------------------------------------------------------------------------------------------------------------
// Moves the events `is_desync` names to the front, keeping the order inside both groups (a batch is handled front to back and ends at the first ending event).
template<class V, class F> void desync_first(V& events, F is_desync)
{
    std::stable_partition(events.begin(), events.end(), is_desync);
}

// ---- 3. Register write-back skips -------------------------------------------------------------------------------------------------------------------------------
enum class RegSkip { None, NoSave, Ended, Moved, NotHeld, Depth };
// have_save: the ring holds the target tick's register save; the rest describe one thread saved there: its HLE marker kind and caller lr at the save, and now.
inline RegSkip regs_skip_kind(bool have_save, bool alive_now, uint32_t kind_was, uint32_t lr_was, uint32_t kind_now, uint32_t lr_now)
{
    if (!have_save) return RegSkip::NoSave;
    if (!alive_now) return RegSkip::Ended;
    if (kind_now != kind_was || lr_now != lr_was) return RegSkip::Moved;
    return RegSkip::None;
}
// FIX (test16, root cause of the t15-e 2v2 host crash, research/CRIFS_ROOT_CAUSE.md): the toolkit's sys_lwcond_wait is a 1 ms poll, so a CRI thread "parked" in
// its wait runs guest code about 1000 times a second. The save and the write-back ran with the threads going, so a thread could leave its wait between the
// census and the copy: a write-back put the r31 of the wait (the CRI event, 0x009683E0) into the server loop (func_004D429C), which then called through the
// event's lwmutex owner word (tid 15 = 0x0000000F). Now both run with the saved threads suspended (held), and "the same wait" also needs the same guest stack
// pointer: the CRI wait function is called from 4 places, so the same call site (lr 0x004D3D4C) is reached at different stack depths (idle 0xD00F1EE0, a
// decompression wait 0x80 deeper), and r1 from the other depth would move the stack by a frame.
// held: the thread was suspended for the census and the copy; sp: its r1 at the save and now.
inline RegSkip regs_skip_kind(bool have_save, bool alive_now, bool held, uint32_t kind_was, uint32_t lr_was, uint64_t sp_was, uint32_t kind_now, uint32_t lr_now,
                              uint64_t sp_now)
{
    const RegSkip r = regs_skip_kind(have_save, alive_now, kind_was, lr_was, kind_now, lr_now);
    if (r != RegSkip::None) return r;
    if (!held) return RegSkip::NotHeld;
    if (sp_now != sp_was) return RegSkip::Depth;
    return RegSkip::None;
}
// A register save is taken only from a held thread in an HLE call (kind != 0) whose marker is reliable.
inline bool regs_save_ok(bool held, bool alive, uint32_t kind, bool unreliable) { return held && alive && kind != 0 && !unreliable; }
inline const char* regs_skip_name(RegSkip s)
{
    switch (s) {
    case RegSkip::NoSave: return "no save of that tick";
    case RegSkip::Ended: return "thread ended";
    case RegSkip::Moved: return "not parked in the same wait";
    case RegSkip::NotHeld: return "could not be suspended for the write-back";
    case RegSkip::Depth: return "parked at the same call site at another stack depth";
    default: return "written back";
    }
}

// ---- 4. Loader boundary wait ------------------------------------------------------------------------------------------------------------------------------------
constexpr uint32_t kLoaderIdleLr = 0x0052E658u;   // sp_file_server_load_thread's idle wait (room 34: where it sat at a clean save)
// FIX (test16, loader determinism barrier; crifs-b-2b desync at tick 3908, camera, after "loader still busy after 100 ms" on both PCs): a loader job that spans a
// tick boundary finishes on the PC's timing, so its result lands on different ticks on the two PCs. The boundary now waits until the loader is idle up to
// kLoaderWaitMs = 2000 (was 100): a job taken in tick T is done before T + 1 runs, on every PC and in every re-run.
constexpr double kLoaderWaitMs = 2000.0;          // one wait
// FIX (test16 review, should-fix a): a main-loop iteration can call the wait more than once (before the session update, then again in each pass of the hold for
// a tick), and three give-ups in a row were 3 x 2 s at one boundary, close to the session's 5 s disconnect grace. All the waits of one iteration now share
// kLoaderTickBudgetMs; with the 400 ms hold for a tick on top that stays well under the grace.
constexpr double kLoaderTickBudgetMs = 2000.0;
constexpr double kLoaderHoldMs = 400.0;           // jsp_net_game.cpp: the hold for a tick (render-only frame) waits at most this long
constexpr double kDisconnectGraceMs = 5000.0;     // GekkoNet's disconnect timeout (jsp_net_session.h disconnect_timeout_ms default)
static_assert(kLoaderTickBudgetMs + kLoaderHoldMs < kDisconnectGraceMs - 1000.0, "the loader barrier must stay well under the disconnect grace");
// The bound of the next wait in an iteration that already spent `spent_ms` in loader waits: 0 = no wait at all (the budget is used up).
inline double loader_bound_ms(double spent_ms)
{
    if (!(spent_ms < kLoaderTickBudgetMs)) return 0.0;
    return std::min(kLoaderWaitMs, kLoaderTickBudgetMs - spent_ms);
}
// FIX (test16 review C1): only a full-length wait (bound = kLoaderWaitMs) that ends busy is a timeout of the gate (jrg::LoaderGate::result, its off switch). A
// wait the iteration budget cut short (say 0.1 s left) says nothing about the loader: not counted, else the barrier could switch itself off too soon. An idle
// outcome always counts (it resets the run of timeouts).
inline bool loader_outcome_counts(bool idle, double bound_ms) { return idle || bound_ms >= kLoaderWaitMs; }
// FIX (test16 review, should-fix b): the wait stops at once when the session failed or the window is closing (nothing to keep in step any more).
inline bool loader_wait_stop(bool session_failed, bool quitting) { return session_failed || quitting; }
constexpr int kLoaderMissesOff = 3;               // timeouts in a row that turn the wait off for the rest of the match
inline bool loader_idle(bool alive, uint32_t kind, uint32_t lr) { return !alive || (kind != 0 && lr == kLoaderIdleLr); }   // an ended loader waits for nothing
// FIX (test16): the exact test. The idle loop (func at 0x0052E5xx) waits through the call at 0x0052E654, then reads its job word [r24 + 0x34] (r24 = its server
// object, callee-saved): nonzero = a job is posted and it runs it next. A loader in its wait with the word set is NOT idle (the old test passed it, and the job
// then ran during the next tick on the PC's timing). word_known = false (r24 not readable): the old test.
constexpr uint32_t kLoaderJobWord = 0x34u;
inline bool loader_idle_exact(bool alive, uint32_t kind, uint32_t lr, bool word_known, uint32_t word)
{
    if (!loader_idle(alive, kind, lr)) return false;
    return !alive || !word_known || word == 0;
}
struct LoaderGate {
    int misses = 0; bool off = false; uint64_t waits = 0, timeouts = 0;
    // The outcome of one boundary's wait (idle = the loader was seen idle on two samples in a row inside the bound). True when this outcome turned the wait off.
    bool result(bool idle)
    {
        waits++;
        if (idle) { misses = 0; return false; }
        timeouts++;
        if (off || ++misses < kLoaderMissesOff) return false;
        off = true; return true;
    }
};

// ---- 5. Switch agreement ----------------------------------------------------------------------------------------------------------------------------------------
// FIX (test16 review, should-fix c): JSP_NET_LOADER_WAIT and JSP_SNAPSHOT_SITE_IDLE change when the loader's work lands relative to the ticks and whether a
// restore goes on, so two PCs must use the same values. Folded into the rollback build word both sides compare (BuildMismatch, the version message), as the
// sound barrier's switches are (jsp_fs_idle.h fold_build): the defaults (both on) leave the word as it is; any other set gives a different word, and two PCs
// with the same set still match.
inline bool guard_default(bool loader_wait, bool site_idle) { return loader_wait && site_idle; }
inline uint32_t fold_guard_build(uint32_t build, bool loader_wait, bool site_idle)
{
    if (guard_default(loader_wait, site_idle)) return build;
    const uint32_t bits = 0x4C440000u | (loader_wait ? 1u : 0u) | (site_idle ? 2u : 0u);   // "LD" tag: never the same bits as the sound barrier's fold
    uint64_t h = 0xCBF29CE484222325ull;   // FNV-1a over the build word and the switch bits
    for (int i = 0; i < 4; i++) { h ^= (build >> (8 * i)) & 0xFFu; h *= 0x100000001B3ull; }
    for (int i = 0; i < 4; i++) { h ^= (bits >> (8 * i)) & 0xFFu; h *= 0x100000001B3ull; }
    uint32_t out = (uint32_t)(h ^ (h >> 32));
    if (out == build) out ^= 0xA5A5A5A5u;
    return out;
}

}  // namespace jrg
