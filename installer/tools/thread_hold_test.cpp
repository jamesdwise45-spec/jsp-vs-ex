// thread_hold_test.cpp -- host test of jth::Hold (installer/port/jsp/jsp_thread_hold.h, FIX test16) with a real thread that behaves like a CRI server thread
// in the toolkit's 1 ms lwcond poll: it sets a "parked" marker, sleeps, clears the marker and runs "guest code" that moves its register pair (sp, r31) between
// two consistent frames. The port's old way (look at the marker, then copy / write without stopping the thread) is run with a gap between the look and the
// copy, as JSP_NET_REGS_RACE_US does in the game: it must tear (a copy whose sp and r31 come from different frames, or a write-back the thread sees half done).
// With the hold (suspend, look, copy, resume) it must never tear. Windows only.   bash installer/tools/thread_hold_test.sh
#include "../port/jsp/jsp_thread_hold.h"
#include <mmsystem.h>   // timeBeginPeriod: the game runs with a 1 ms timer ("[host] timer 1 ms ok"), so its lwcond poll really is 1 ms
#include <atomic>
#include <cstdio>
#include <cstdint>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

struct FakeCtx { volatile uint64_t sp, r31; };
static FakeCtx g_ctx;
static std::atomic<int> g_parked{0}, g_stop{0};
static std::atomic<uint32_t> g_seen_torn{0}, g_cycles{0};   // g_cycles: the worker's finished loop passes (each ends with its tear check)
constexpr uint64_t kWaitSp = 0xD00F1EE0, kWaitR31 = 0x009683E0, kLoopSp = 0xD00F1FD0, kLoopR31 = 0x00968358;   // the two frames of the t15-e crash

static void spin_us(int us) { LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); do { QueryPerformanceCounter(&b); } while ((b.QuadPart - a.QuadPart) * 1000000 / f.QuadPart < us); }
static DWORD WINAPI worker(void*)
{
    while (!g_stop.load()) {
        g_ctx.sp = kWaitSp; g_ctx.r31 = kWaitR31;   // enter the wait frame
        g_parked.store(1);
        Sleep(1);                                    // the toolkit's 1 ms poll
        g_parked.store(0);
        g_ctx.sp = kLoopSp;                          // the server loop's frame (two stores: a copy in between tears)
        for (volatile int i = 0; i < 200; i++) {}
        g_ctx.r31 = kLoopR31;
        spin_us(1000);                               // the loop's work (a request), about as long as the wait
        if (g_ctx.sp != kLoopSp || g_ctx.r31 != kLoopR31) g_seen_torn++;   // a write-back of the wait frame landed in the loop (the t15-e crash)
        g_ctx.sp = kLoopSp; g_ctx.r31 = kLoopR31;
        g_cycles++;
    }
    return 0;
}
static void gap(int us) { spin_us(us); }
// FIX (int16 flake under load: 1 tear counted WITH the hold): a write-back of the unheld phase lands in the loop and is only checked at the loop's end, up to a
// cycle later, so it could be counted in the held phase. A phase ends only after the worker finished 2 more full passes (every earlier write is checked by then).
static bool settle() { const uint32_t c = g_cycles.load(); for (int i = 0; i < 5000; i++) { if (g_cycles.load() >= c + 2) return true; Sleep(1); } return false; }
static uint32_t g_lcg = 12345;
static void jitter() { g_lcg = g_lcg * 1103515245u + 12345u; spin_us((int)((g_lcg >> 8) % 3000u)); }   // a random phase against the worker's ~3 ms cycle (no lock-step)
static bool consistent(uint64_t sp, uint64_t r31) { return (sp == kWaitSp && r31 == kWaitR31) || (sp == kLoopSp && r31 == kLoopR31); }

// One save: a copy taken while the marker said "parked". Returns 1 when the copy is torn or is not the wait frame (what the port would write back later).
static int save_once(DWORD tid, bool hold, int gap_us)
{
    jitter();
    jth::Hold h;
    if (hold && !h.add(tid)) return 0;
    if (!g_parked.load()) return 0;   // the census: not parked, nothing taken
    gap(gap_us);
    const uint64_t sp = g_ctx.sp;
    gap(gap_us);
    const uint64_t r31 = g_ctx.r31;
    return (!consistent(sp, r31) || sp != kWaitSp) ? 1 : 0;
}
// One write-back of the wait frame into a thread the marker says is parked: a torn write is seen by the worker (g_seen_torn).
static void restore_once(DWORD tid, bool hold, int gap_us)
{
    jitter();
    jth::Hold h;
    if (hold && !h.add(tid)) return;
    if (!g_parked.load()) return;
    gap(gap_us);
    g_ctx.sp = kWaitSp;
    gap(gap_us);
    g_ctx.r31 = kWaitR31;
}

int main()
{
    timeBeginPeriod(1);
    DWORD tid = 0;
    HANDLE th = CreateThread(nullptr, 0, worker, nullptr, 0, &tid);
    CHECK(th != nullptr);
    { jth::Hold self; CHECK(!self.add(GetCurrentThreadId()) && self.n == 0 && self.failed == 1); }   // never the caller's own thread
    { jth::Hold bad; CHECK(!bad.add(0) && bad.n == 0); }
    Sleep(20);
    const int kRuns = 200;
    int torn_old = 0, torn_held = 0;
    for (int i = 0; i < kRuns; i++) torn_old += save_once(tid, false, 1500);
    for (int i = 0; i < kRuns; i++) torn_held += save_once(tid, true, 1500);
    std::printf("save: %d of %d copies torn without the hold, %d with it\n", torn_old, kRuns, torn_held);
    CHECK(torn_old > 0);    // the race is real (the old way)
    CHECK(torn_held == 0);  // the fix: a held thread cannot move between the look and the copy

    g_seen_torn.store(0);
    for (int i = 0; i < kRuns; i++) restore_once(tid, false, 1500);
    CHECK(settle());
    const uint32_t wb_old = g_seen_torn.exchange(0);
    for (int i = 0; i < kRuns; i++) restore_once(tid, true, 1500);
    CHECK(settle());
    const uint32_t wb_held = g_seen_torn.load();
    std::printf("write-back: the thread ran with a half-written frame %u times without the hold, %u with it\n", wb_old, wb_held);
    CHECK(wb_old > 0);
    CHECK(wb_held == 0);

    { jth::Hold h; CHECK(h.add(tid) && h.n == 1); h.release(); CHECK(h.n == 0); }   // release resumes (the worker keeps going below)
    const uint32_t before = g_parked.load() + 0; (void)before;
    Sleep(10);
    g_stop.store(1);
    CHECK(WaitForSingleObject(th, 2000) == WAIT_OBJECT_0);   // the worker was resumed every time (it can end)
    CloseHandle(th);
    std::printf("%s (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
