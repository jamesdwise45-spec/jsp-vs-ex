// Host test of installer/port/jsp/jsp_fs_idle.h (FIX test14, the sound barrier of jsp_net_game.cpp): the exact idle test against the old (leaky) one, driven
// by sequences of the events the toolkit counts (patch 7950: lwcond signals and wait entries; patch 7951: SPU job starts), including the race of
// BARRIER-COST.md (a request posted while the file thread sleeps in its 1 ms poll), stale wait records, the wait loop's 500 ms bound, the per-match
// statistics and late pickups, the JSP_NET_FS_EXACT / JSP_NET_FS_MID switches and the middle wait of a 2-cycle tick.
// Run: installer/tools/fs_idle_test.sh
#include "../port/jsp/jsp_fs_idle.h"
#include <cstdio>
#include <map>
#include <random>
#include <string>
#include <vector>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
using namespace jfi;

// ---- a model of the toolkit and the CRI event, close to the code ---------------------------------------------------------------------------------------------
// The CRI event (func_004D3CE4 / func_004D3E64): wait = lock; if (!flag) sys_lwcond_wait; flag = 0; unlock. set = lock; signal_all; flag = 1; unlock.
// sys_lwcond_wait (patch 7950): record (ea, counter) under the lwmutex, release, sleep (the poll), reacquire (marker kind 3), exit record.
struct Toolkit {
    std::map<uint32_t, uint32_t> sig;           // per lwcond (no hash collisions in the model)
    struct Rec { bool any = false; uint32_t ea = 0, seq = 0, entered = 0, woke = 0; int64_t woke_t = 0; } rec[8];
    uint32_t push = 0, chain = 0;
};
enum class St { Working, InWait, Reacquire, Dead };
struct FileThread {
    int idx; uint32_t ea; St st = St::Working; bool flag = false; bool rec_pending = false;   // rec_pending: in the wait's marker but the record not yet written
    uint32_t seq_in = 0;
};
struct World {
    Toolkit tk; std::vector<FileThread> th; int64_t now = 0;
    FileThread& add(uint32_t ea) { th.push_back(FileThread{(int)th.size(), ea}); return th.back(); }
    // event set by any thread (the server cycle, another file thread, the main thread)
    void post(int i) { FileThread& t = th[i]; tk.sig[t.ea]++; t.flag = true; }
    // the thread calls the event wait: a set flag means no sys_lwcond_wait at all (it consumes and stays working)
    void call_wait(int i, bool stale_window = false)
    {
        FileThread& t = th[i];
        if (t.flag) { t.flag = false; t.st = St::Working; return; }
        t.st = St::InWait;   // the HLE marker is set first (ps3_hle_call), then sys_lwcond_wait writes the record
        if (stale_window) { t.rec_pending = true; return; }
        write_rec(i);
    }
    void write_rec(int i)
    {
        FileThread& t = th[i]; Toolkit::Rec& r = tk.rec[i];
        t.rec_pending = false; t.seq_in = tk.sig[t.ea];
        r.any = true; r.ea = t.ea; r.seq = t.seq_in; r.entered++;
    }
    // the poll sleep ends (or a real wake): reacquire, exit record, flag check by the guest
    void wake(int i)
    {
        FileThread& t = th[i];
        if (t.st != St::InWait) return;
        if (tk.sig[t.ea] != t.seq_in) { tk.rec[i].woke++; tk.rec[i].woke_t = now; }
        if (t.flag) { t.flag = false; t.st = St::Working; }   // a request: work on it
        else call_wait(i);                                     // a poll wake: straight back into the wait
    }
    Look look() const
    {
        Look l; l.spu_push = tk.push; l.spu_chain = tk.chain; l.n = (int)th.size();
        if (spu_busy(l)) return l;
        l.threads = true;
        for (const FileThread& t : th) {
            Thr& x = l.t[t.idx];
            x.alive = t.st != St::Dead;
            x.kind = t.st == St::InWait ? 1u : t.st == St::Reacquire ? 3u : 0u;
            x.lr = t.st == St::InWait ? kCriWaitLr : 0u;
            x.obj = t.ea;
            const Toolkit::Rec& r = tk.rec[t.idx];
            x.rec = r.any; x.rec_ea = r.ea; x.rec_seq = r.seq;
            auto it = tk.sig.find(r.ea); x.sig_now = it == tk.sig.end() ? 0 : it->second;
        }
        return l;
    }
};

static bool pass(const World& w, bool exact) { const Look a = w.look(), b = w.look(); return judge_pair(a, b, exact).cause == Cause::None; }

static void test_race()
{
    World w; w.add(0x10010000u); w.add(0x10010040u);
    w.call_wait(0); w.call_wait(1);
    CHECK(pass(w, false) && pass(w, true));                 // both parked, nothing posted: both tests pass
    // THE RACE: the server posts a read for thread 0 while it sleeps in its 1 ms poll. The old test passes (the thread is "in the wait"), the exact one refuses.
    w.post(0);
    CHECK(pass(w, false));
    CHECK(!pass(w, true));
    const Look l = w.look();
    CHECK(judge(l, true).cause == Cause::Posted && judge(l, true).thr == 0 && judge(l, true).lr == kCriWaitLr);
    CHECK(pending_at_pass(l) == 1);                          // a leaky pass here would be counted as a pass with a request posted
    // the poll ends: the thread takes the request and works (busy for both tests), then parks again: both pass
    w.wake(0);
    CHECK(!pass(w, false) && !pass(w, true) && judge(w.look(), true).cause == Cause::NotInWait);
    w.call_wait(0);
    CHECK(pass(w, true) && pending_at_pass(w.look()) == 0);
    CHECK(w.tk.rec[0].woke == 1 && w.tk.rec[1].woke == 0);   // a signalled wake for thread 0 only
    // a poll wake with nothing posted re-enters at once and stays idle
    w.wake(1);
    CHECK(pass(w, true) && w.tk.rec[1].entered == 2 && w.tk.rec[1].woke == 0);
    // a request posted BEFORE the thread reaches its wait: the flag is set, the wait is skipped, the thread works (busy)
    w.post(1); w.wake(1);   // (wake = it finished the poll; the flag sends it to work)
    CHECK(!pass(w, true));
    w.post(1);              // a second request while it works: its next event wait finds the flag, no sys_lwcond_wait
    w.call_wait(1);
    CHECK(w.th[1].st == St::Working && !pass(w, true));
    w.call_wait(1);
    CHECK(pass(w, true));
}

static void test_stale_record()
{
    World w; w.add(0x2000u);
    w.call_wait(0);
    w.post(0); w.wake(0);                 // a request, taken
    CHECK(!pass(w, true));
    w.post(0);                            // another one while it works (flag 1) ...
    w.call_wait(0);                       // ... consumed by the next event wait (no sys_lwcond_wait), still working
    // it enters the wait again: marker set, record not yet written (a few ns in the toolkit): the stale record differs from the counter -> refused (stricter)
    w.call_wait(0, true);
    CHECK(w.th[0].st == St::InWait && w.th[0].rec_pending);
    CHECK(pass(w, false) && !pass(w, true) && judge(w.look(), true).cause == Cause::Posted);
    w.write_rec(0);
    CHECK(pass(w, true));
    // stale with no signal since the previous entry: the record still matches, and nothing is posted (the flag was 0 at the check) -> pass is right
    w.wake(0); w.call_wait(0, true);
    CHECK(pass(w, true));
    // a record for another lwcond than the marker's: refused
    Look l = w.look(); l.t[0].obj = 0x3000u;
    CHECK(judge(l, true).cause == Cause::Posted && judge(l, false).cause == Cause::None);
    // no record at all (the thread never entered a wait): refused by the exact test
    l = w.look(); l.t[0].rec = false;
    CHECK(judge(l, true).cause == Cause::Posted);
}

static void test_spu_and_markers()
{
    World w; w.add(0x5000u); w.add(0x5100u); w.add(0x5200u);
    for (int i = 0; i < 3; i++) w.call_wait(i);
    Look a = w.look();
    CHECK(judge(a, true).cause == Cause::None);
    a.spu_chain = 1; CHECK(judge(a, false).cause == Cause::SpuChain && judge(a, true).cause == Cause::SpuChain);
    a.spu_chain = 0; a.spu_jq = 2; CHECK(judge(a, true).cause == Cause::SpuJq);
    a.spu_jq = 0; a.spu_js = 1; CHECK(judge(a, true).cause == Cause::SpuJobServer);
    a.spu_js = 0;
    // a job started and finished between the two looks: nothing in flight at either, but the job counter moved -> the exact pair refuses
    Look b = a; b.spu_push = a.spu_push + 1;
    CHECK(judge_pair(a, b, false).cause == Cause::None && judge_pair(a, b, true).cause == Cause::SpuPushMoved);
    // a request posted and fully handled between the looks (the thread is back in its wait with a new record): the exact pair refuses on the counter
    Look c = w.look();
    w.post(2); w.wake(2); w.call_wait(2);
    Look d = w.look();
    CHECK(judge(c, true).cause == Cause::None && judge(d, true).cause == Cause::None);
    CHECK(judge_pair(c, d, true).cause == Cause::SigMoved && judge_pair(c, d, true).thr == 2 && judge_pair(c, d, false).cause == Cause::None);
    // a thread outside the wait (working, or reacquiring the lwmutex: marker kind 3, lr 0) is busy for both tests; a dead one is ignored
    w.th[1].st = St::Reacquire;
    Verdict v = judge(w.look(), true);
    CHECK(v.cause == Cause::NotInWait && v.thr == 1 && v.kind == 3 && v.lr == 0);
    CHECK(judge(w.look(), false).cause == Cause::NotInWait);
    w.th[1].st = St::Dead;
    CHECK(pass(w, true));
}

// exact never passes where the old test would not (it is the old test plus conditions): random looks
static void test_exact_implies_leaky()
{
    std::mt19937 rng(1234);
    int exact_pass = 0, leaky_pass = 0;
    for (int k = 0; k < 200000; k++) {
        Look a, b;
        auto fill = [&](Look& l) {
            l.spu_push = rng() % 3; l.spu_chain = rng() % 8 == 0; l.spu_jq = rng() % 16 == 0; l.spu_js = rng() % 16 == 0; l.n = 1 + rng() % 6; l.threads = true;
            for (int i = 0; i < l.n; i++) {
                Thr& t = l.t[i]; t.alive = rng() % 8 != 0; t.kind = rng() % 4 == 0 ? 0 : (rng() % 4 == 0 ? 3 : 1); t.lr = rng() % 5 == 0 ? 0x1234u : kCriWaitLr;
                t.obj = 0x100u + (rng() % 2) * 8; t.rec = rng() % 10 != 0; t.rec_ea = 0x100u + (rng() % 2) * 8; t.rec_seq = rng() % 3; t.sig_now = rng() % 3;
            }
        };
        fill(a); b = a; if (rng() % 2) fill(b);
        const bool e = judge_pair(a, b, true).cause == Cause::None, l = judge_pair(a, b, false).cause == Cause::None;
        exact_pass += e; leaky_pass += l;
        if (e && !l) { CHECK(false); break; }
        if (e) CHECK(pending_at_pass(b) == 0);   // an exact pass never has a request posted
    }
    std::printf("  random looks: leaky passes %d, exact passes %d (exact implies leaky)\n", leaky_pass, exact_pass);
    CHECK(exact_pass > 0 && exact_pass < leaky_pass);
}

// the wait loop on a fake clock: the race costs the exact test one poll plus the read; a thread that never parks ends at the 500 ms bound
static void test_run_wait()
{
    // the scenario: thread 0 sleeps in its poll, a read was posted 0.3 ms ago; the poll ends at t = 1 ms, the read takes 3 ms, then the thread parks
    for (int exact = 0; exact < 2; exact++) {
        World w; w.add(0x7000u); w.call_wait(0); w.post(0);
        double t = 0; int phase = 0; Look a, b; bool to = false;
        auto look = [&](Look* l) {
            t += 0.01;                                              // a look costs 10 us
            if (phase == 0 && t >= 1.0) { w.wake(0); phase = 1; }   // the poll ends: the thread takes the request
            if (phase == 1 && t >= 4.0) { w.call_wait(0); phase = 2; }
            *l = w.look();
        };
        const Verdict last = run_wait(look, [&] { return t; }, [] {}, [](int) {}, exact == 1, 500.0, a, b, &to);
        std::printf("  race, %s test: passed at %.2f ms (last cause %s)\n", exact ? "exact" : "leaky", t, cause_name(last.cause));
        CHECK(!to);
        if (!exact) CHECK(t < 0.1 && last.cause == Cause::None && pending_at_pass(b) == 1);   // the old test passes at once with the read still posted
        else CHECK(t >= 4.0 && t < 4.1 && last.cause == Cause::NotInWait && pending_at_pass(b) == 0);
    }
    // never idle: the bound holds for both tests
    for (int exact = 0; exact < 2; exact++) {
        World w; w.add(0x7100u);   // working forever
        double t = 0; Look a, b; bool to = false; int idles = 0;
        const Verdict last = run_wait([&](Look* l) { t += 0.05; *l = w.look(); }, [&] { return t; }, [] {}, [&](int) { idles++; }, exact == 1, 500.0, a, b, &to);
        CHECK(to && t > 500.0 && t < 500.2 && last.cause == Cause::NotInWait && idles > 0);
    }
    // signals that keep coming on a parked thread's lwcond (somebody posts faster than it is woken): the exact test waits, still bounded
    {
        World w; w.add(0x7200u); w.call_wait(0);
        double t = 0; Look a, b; bool to = false;
        run_wait([&](Look* l) { t += 0.05; w.tk.sig[0x7200u]++; *l = w.look(); }, [&] { return t; }, [] {}, [](int) {}, true, 500.0, a, b, &to);
        CHECK(to);
    }
}

static void test_stats_and_pickups()
{
    Stats s;
    Verdict idle; s.add(idle, false, 0.01);
    Verdict p; p.cause = Cause::Posted; p.thr = 1; p.kind = 1; p.lr = kCriWaitLr; s.add(p, false, 1.5);
    Verdict bz; bz.cause = Cause::NotInWait; bz.thr = 1; bz.kind = 2; bz.lr = 0x004D4000u; s.add(bz, false, 7.0);
    Verdict sp; sp.cause = Cause::SpuChain; s.add(sp, false, 3.0); s.add(sp, true, 500.0);
    CHECK(s.n[(int)Cause::None] == 1 && s.n[(int)Cause::Posted] == 1 && s.n[(int)Cause::NotInWait] == 1 && s.n[(int)Cause::SpuChain] == 1 && s.n[(int)Cause::Timeout] == 1);
    CHECK(s.thr[1].busy == 1 && s.thr[1].posted == 1 && s.thr[1].worst_ms == 7.0 && s.thr[1].worst_lr == 0x004D4000u);
    s.mid_skipped = 4;
    const uint32_t tids[2] = {10, 11};
    const std::string line = s.line(tids, 2);
    std::printf("  %s\n", line.c_str());
    CHECK(line.find("posted 1/1.5 ms") != std::string::npos && line.find("tid 11 busy 1/7.0 ms posted 1/1.5 ms worst 7.0 ms (kind 2 lr 0x004D4000)") != std::string::npos);
    CHECK(line.find("timeout 1/500.0 ms") != std::string::npos && line.find("middle waits skipped 4") != std::string::npos && line.find("tid 10") == std::string::npos);
    // late pickups: a signalled wake 1 ms after the pass (posted before it: an escape), one 5 ms after (outside the window), a poll wake (not counted)
    World w; w.add(0x9000u); w.add(0x9100u); w.add(0x9200u);
    for (int i = 0; i < 3; i++) w.call_wait(i);
    w.post(0);
    const Look b = w.look();
    PassMark m; Pickups pk;
    uint32_t woke[3] = {w.tk.rec[0].woke, w.tk.rec[1].woke, w.tk.rec[2].woke};
    mark_pass(m, 1000, b, woke, 3);
    CHECK(m.pend[0] && !m.pend[1] && !m.pend[2]);
    w.now = 1001; w.wake(0);                    // signalled, 1 tick after
    w.post(1); w.now = 1005; w.wake(1);         // posted after the pass, woken 5 ticks after
    w.now = 1001; w.wake(2);                    // poll wake
    uint32_t woke2[3] = {w.tk.rec[0].woke, w.tk.rec[1].woke, w.tk.rec[2].woke};
    int64_t wt[3] = {w.tk.rec[0].woke_t, w.tk.rec[1].woke_t, w.tk.rec[2].woke_t};
    check_pickups(m, pk, woke2, wt, 3, 2);      // window = 2 ticks
    CHECK(pk.late == 1 && pk.late_pending == 1 && !m.valid);
    check_pickups(m, pk, woke2, wt, 3, 2);      // no mark: nothing more
    CHECK(pk.late == 1);
    mark_pass(m, 2000, b, woke2, 3);
    wt[1] = 2001; woke2[1]++;                   // posted after this pass, woken inside the window: a pickup, not an escape
    check_pickups(m, pk, woke2, wt, 3, 2);
    CHECK(pk.late == 2 && pk.late_pending == 1);
}

static void test_switches()
{
    Mode m = resolve(nullptr, nullptr); CHECK(m.exact && !m.mid);
    m = resolve("", ""); CHECK(m.exact && !m.mid);
    m = resolve("1", nullptr); CHECK(m.exact && !m.mid);
    m = resolve("0", nullptr); CHECK(!m.exact && m.mid);      // the old test keeps the middle wait (its second look)
    m = resolve("0", "0"); CHECK(!m.exact && !m.mid);
    m = resolve("1", "1"); CHECK(m.exact && m.mid);
    m = resolve(nullptr, "x"); CHECK(m.exact && !m.mid);      // not 0/1: the default
    // the waits of one tick: one before every cycle, one after a cycle only if wait_after_cycle
    auto waits = [](int parts, bool mid) { int n = 0; for (int k = 1; k <= parts; k++) { n++; if (wait_after_cycle(k, parts, mid)) n++; } return n; };
    CHECK(waits(2, true) == 4 && waits(2, false) == 3);       // W1 c1 W2 | W3 c2 W4  ->  W1 c1 | W3 c2 W4
    CHECK(waits(1, true) == 2 && waits(1, false) == 2);       // one cycle: both waits always
    CHECK(waits(3, false) == 4 && waits(4, false) == 5);
    CHECK(!wait_after_cycle(1, 2, false) && wait_after_cycle(2, 2, false) && wait_after_cycle(1, 2, true) && wait_after_cycle(1, 1, false));
}

int main()
{
    test_race();
    test_stale_record();
    test_spu_and_markers();
    test_exact_implies_leaky();
    test_run_wait();
    test_stats_and_pickups();
    test_switches();
    std::printf("%s fs_idle_test (%d failures)\n", fails ? "FAIL" : "PASS", fails);
    return fails ? 1 : 0;
}
