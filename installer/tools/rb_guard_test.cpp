// Host test of installer/port/jsp/jsp_rb_guard.h (FIX test13, the rollback guards of jsp_net_game.cpp): the NULL-call loop counter (once per boundary epoch, per
// thread, reset by a new epoch), the desync-first order of one batch of session events, the reasons a helper-thread register write-back is skipped, and the loader
// boundary wait's off switch after timeouts in a row, its per-iteration budget and stop, and the guard switch fold. Run: installer/tools/rb_guard_test.sh
#include "../port/jsp/jsp_rb_guard.h"
#include <cstdio>
#include <string>
#include <vector>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void test_nullcall()
{
    using namespace jrg;
    NcThread a, b;
    int fired = 0;
    for (uint32_t i = 0; i < kNullCallsPerTick - 1; i++) fired += nc_count(a, 7);
    CHECK(fired == 0 && a.n == kNullCallsPerTick - 1);
    CHECK(nc_count(a, 7));                                   // the 32nd NULL call of the tick raises the flag
    for (int i = 0; i < 1000; i++) fired += nc_count(a, 7);  // a loop goes on: no second report in the same epoch
    CHECK(fired == 0);
    for (uint32_t i = 0; i < kNullCallsPerTick - 1; i++) fired += nc_count(b, 7);   // another thread counts on its own
    CHECK(fired == 0);
    // a new boundary epoch starts the count again: a few NULL calls per tick never reach the limit (the healthy case: none at all in 12 field logs)
    NcThread c;
    for (uint32_t ep = 0; ep < 500; ep++) for (int i = 0; i < 5; i++) fired += nc_count(c, ep);
    CHECK(fired == 0);
    // a loop that spans epochs (the main thread is stuck in a gate: no boundary, no new epoch) still fires within its epoch
    NcThread d; uint32_t calls = 0; bool hit = false;
    while (!hit && calls < 10000) { hit = nc_count(d, 42); calls++; }
    CHECK(hit && calls == kNullCallsPerTick);
    CHECK(nc_count(d, 43, 1));   // a custom limit of 1 fires on the first call of an epoch
    std::printf("null-call counter: ok\n");
}

// FIX (test15): the target classes of the NULL-call guard. t15-e crash: a call to 0x0000000F (CRI FS thread) reached the toolkit's stuck counter and exit(3).
static void test_nc_kind()
{
    using namespace jrg;
    CHECK(nc_kind(0) == NcKind::Null);
    CHECK(nc_kind(0x0000000Fu) == NcKind::Bad);                 // the t15-e target
    CHECK(nc_kind(4) == NcKind::Bad && nc_kind(0xFFFCu) == NcKind::Bad && nc_kind(kCodeLow - 4) == NcKind::Bad);
    CHECK(nc_kind(kCodeLow) == NcKind::None);                   // game .text starts here
    CHECK(nc_kind(0x004862B0u) == NcKind::None && nc_kind(0x004D429Cu) == NcKind::None && nc_kind(0x0036FA74u) == NcKind::None);   // real entries
    CHECK(nc_kind(0x004D435Eu) == NcKind::Bad && nc_kind(0x004D435Du) == NcKind::Bad);   // misaligned in the code segment
    CHECK(nc_kind(0x30012520u) == NcKind::None && nc_kind(0x30012521u) == NcKind::Bad);  // PRX region: aligned ok, misaligned bad
    // the data range stays the toolkit's (garbage vcall: no-op with r3 = 0), aligned or not
    CHECK(nc_kind(0x10000000u) == NcKind::None && nc_kind(0x1234567Bu) == NcKind::None && nc_kind(0x2FFFFFFFu) == NcKind::None);
    CHECK(nc_kind(0x40000000u) == NcKind::None && nc_kind(0xD00F1FD0u) == NcKind::None);   // high and aligned: today's path (HLE inject sentinels)
    CHECK(nc_kind(0x40000002u) == NcKind::Bad);
    // the prefilter never hides a target nc_kind() names, and passes over every aligned code target
    const uint32_t probe[] = {0u, 1u, 0xFu, 0xFFFFu, 0x10000u, 0x10001u, 0x004D435Cu, 0x0FFFFFFCu, 0x0FFFFFFEu, 0x10000000u, 0x10000001u, 0x2FFFFFFDu,
                              0x30000000u, 0x3FFFFFFFu, 0x40000000u, 0x40000003u, 0xFFFFFFFCu, 0xFFFFFFFFu};
    for (uint32_t t : probe) { if (nc_kind(t) != NcKind::None) CHECK(nc_suspect(t)); }
    for (uint32_t t = kCodeLow; t < 0x00800000u; t += 4) if (nc_suspect(t)) { CHECK(!nc_suspect(t)); break; }
    for (uint32_t t = 0; t < 0x20000u; t++) { const bool bad = nc_kind(t) == NcKind::Bad; if (bad != (t != 0 && (t < kCodeLow || (t & 3u)))) { CHECK(false); break; } }
    // a loop on a Bad target trips the same per-tick counter as a NULL loop, long before the toolkit's 2000-in-a-row abort
    NcThread th; uint32_t calls = 0; bool hit = false;
    while (!hit && calls < 2000) { if (nc_kind(0xFu) != NcKind::None) hit = nc_count(th, 9); calls++; }
    CHECK(hit && calls == kNullCallsPerTick);
    std::printf("null-call target kinds: ok\n");
}

struct Ev { int kind; int id; };   // kind 1 = desync, 2 = disconnected, 0 = other
static void test_desync_first()
{
    std::vector<Ev> v = {{2, 0}, {0, 1}, {2, 2}, {1, 3}, {0, 4}, {1, 5}};
    jrg::desync_first(v, [](const Ev& e) { return e.kind == 1; });
    CHECK(v[0].id == 3 && v[1].id == 5);                             // desyncs first, in their order
    CHECK(v[2].id == 0 && v[3].id == 1 && v[4].id == 2 && v[5].id == 4);   // the rest keep theirs
    std::vector<Ev> w = {{2, 0}, {0, 1}};
    jrg::desync_first(w, [](const Ev& e) { return e.kind == 1; });
    CHECK(w[0].id == 0 && w[1].id == 1);   // no desync: unchanged
    std::vector<Ev> none;
    jrg::desync_first(none, [](const Ev& e) { return e.kind == 1; });
    CHECK(none.empty());
    std::printf("desync first: ok\n");
}

static void test_regs_skip()
{
    using jrg::RegSkip;
    CHECK(jrg::regs_skip_kind(false, true, 2, 0x4D3D4C, 2, 0x4D3D4C) == RegSkip::NoSave);
    CHECK(jrg::regs_skip_kind(true, false, 2, 0x4D3D4C, 0, 0) == RegSkip::Ended);
    CHECK(jrg::regs_skip_kind(true, true, 2, 0x4D3D4C, 2, 0x4D3D84) == RegSkip::Moved);   // a CRI thread caught away from its idle wait (room 38 field lines)
    CHECK(jrg::regs_skip_kind(true, true, 2, 0x4D3D4C, 0, 0x4D3D4C) == RegSkip::Moved);   // running guest code now
    CHECK(jrg::regs_skip_kind(true, true, 1, 0x4D4F30, 1, 0x4D4F30) == RegSkip::None);
    CHECK(std::string(jrg::regs_skip_name(RegSkip::Moved)) == "not parked in the same wait" && std::string(jrg::regs_skip_name(RegSkip::NoSave)) == "no save of that tick");
    // FIX (test16, t15-e root cause): held + same stack pointer. The CRI wait (lr 0x004D3D4C) idle at sp 0xD00F1EE0, a decompression wait 0x80 deeper
    const uint64_t idle = 0xD00F1EE0ull, deep = 0xD00F1E60ull;
    CHECK(jrg::regs_skip_kind(true, true, true, 1, 0x4D3D4C, idle, 1, 0x4D3D4C, idle) == RegSkip::None);
    CHECK(jrg::regs_skip_kind(true, true, true, 1, 0x4D3D4C, idle, 1, 0x4D3D4C, deep) == RegSkip::Depth);    // same call site, other frame: r1 would move the stack
    CHECK(jrg::regs_skip_kind(true, true, false, 1, 0x4D3D4C, idle, 1, 0x4D3D4C, idle) == RegSkip::NotHeld); // could not be suspended: never written while it may run
    CHECK(jrg::regs_skip_kind(true, true, true, 1, 0x4D3D4C, idle, 0, 0, 0) == RegSkip::Moved);             // the older reasons come first
    CHECK(jrg::regs_skip_kind(false, true, true, 1, 0x4D3D4C, idle, 1, 0x4D3D4C, idle) == RegSkip::NoSave);
    CHECK(jrg::regs_skip_kind(true, false, true, 1, 0x4D3D4C, idle, 1, 0x4D3D4C, idle) == RegSkip::Ended);
    CHECK(jrg::regs_save_ok(true, true, 1, false) && !jrg::regs_save_ok(false, true, 1, false) && !jrg::regs_save_ok(true, true, 0, false) && !jrg::regs_save_ok(true, true, 1, true) && !jrg::regs_save_ok(true, false, 1, false));
    CHECK(std::string(jrg::regs_skip_name(RegSkip::Depth)) == "parked at the same call site at another stack depth" && std::string(jrg::regs_skip_name(RegSkip::NotHeld)) == "could not be suspended for the write-back");
    std::printf("register write-back skips: ok\n");
}

static void test_loader_gate()
{
    using namespace jrg;
    CHECK(loader_idle(true, 2, kLoaderIdleLr) && !loader_idle(true, 0, kLoaderIdleLr) && !loader_idle(true, 2, 0x00538404u) && loader_idle(false, 0, 0));
    // FIX (test16): the exact test: in its wait with a job posted is busy; an unreadable job word falls back to the old test; the bound is now 2 s
    CHECK(loader_idle_exact(true, 1, kLoaderIdleLr, true, 0) && !loader_idle_exact(true, 1, kLoaderIdleLr, true, 1) && loader_idle_exact(true, 1, kLoaderIdleLr, false, 7));
    CHECK(!loader_idle_exact(true, 1, 0x00538404u, true, 0) && !loader_idle_exact(true, 0, kLoaderIdleLr, true, 0) && loader_idle_exact(false, 0, 0, true, 5));
    CHECK(kLoaderWaitMs >= 2000.0);
    LoaderGate g;
    CHECK(!g.result(false) && !g.result(false) && !g.off);
    CHECK(!g.result(true) && g.misses == 0);                   // an idle boundary resets the run of timeouts
    CHECK(!g.result(false) && !g.result(false));
    CHECK(g.result(false) && g.off);                          // the third timeout in a row turns it off (reported once)
    CHECK(!g.result(false) && g.off);
    CHECK(g.waits == 7 && g.timeouts == 6);
    std::printf("loader gate: ok\n");
}

// FIX (test16 review): one loader-wait budget per main-loop iteration, the stop on a failed session / closing window, and the switch fold
static void test_loader_budget()
{
    using namespace jrg;
    CHECK(loader_bound_ms(0) == kLoaderWaitMs);                       // a fresh iteration: the full single wait
    CHECK(loader_bound_ms(1500) == 500.0);                            // the rest of the budget only
    CHECK(loader_bound_ms(kLoaderTickBudgetMs) == 0.0 && loader_bound_ms(9999) == 0.0);   // used up: no wait at all
    // the review case: three give-ups at one boundary were 3 x 2 s; with the budget, any number of waits in one iteration stays at the budget
    double spent = 0; int waits = 0;
    for (int i = 0; i < 10; i++) { const double b = loader_bound_ms(spent); if (b <= 0) break; spent += b; waits++; }
    CHECK(spent == kLoaderTickBudgetMs && waits == 1);
    CHECK(kLoaderTickBudgetMs + kLoaderHoldMs < kDisconnectGraceMs);
    // C1: a wait the budget cut short and that ended busy is not a timeout; a full wait is; an idle outcome always counts
    CHECK(!loader_outcome_counts(false, 100.0) && !loader_outcome_counts(false, kLoaderWaitMs - 1) && loader_outcome_counts(false, kLoaderWaitMs));
    CHECK(loader_outcome_counts(true, 100.0) && loader_outcome_counts(true, kLoaderWaitMs));
    {   // the review case: full timeouts and short busy waits interleaved never switch the barrier off before kLoaderMissesOff FULL timeouts in a row
        LoaderGate g; int full = 0;
        for (int i = 0; i < 20 && !g.off; i++) {
            const double b = (i % 2) ? 100.0 : kLoaderWaitMs;   // every second wait gets only 0.1 s of the budget
            if (loader_outcome_counts(false, b)) { g.result(false); full++; }
        }
        CHECK(g.off && full == kLoaderMissesOff && g.timeouts == (uint64_t)kLoaderMissesOff);
    }
    CHECK(loader_wait_stop(true, false) && loader_wait_stop(false, true) && loader_wait_stop(true, true) && !loader_wait_stop(false, false));
    const uint32_t w = 0x1234ABCDu;
    CHECK(fold_guard_build(w, true, true) == w);                       // the defaults leave the word as it is
    const uint32_t a0 = fold_guard_build(w, false, true), a1 = fold_guard_build(w, true, false), a2 = fold_guard_build(w, false, false);
    CHECK(a0 != w && a1 != w && a2 != w && a0 != a1 && a0 != a2 && a1 != a2);   // one PC with a switch off is refused against a default PC
    CHECK(fold_guard_build(w, false, true) == a0);                     // two PCs with the same set still match
    CHECK(fold_guard_build(0x1234ABCEu, false, true) != a0);           // another build stays another word
    std::printf("loader budget, stop and switch fold: ok\n");
}

int main()
{
    test_nullcall();
    test_nc_kind();
    test_desync_first();
    test_regs_skip();
    test_loader_gate();
    test_loader_budget();
    std::printf("%s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
