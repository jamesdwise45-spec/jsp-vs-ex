// jsp_thread_hold.h -- FIX (test16, root cause of the t15-e 2v2 host crash): hold (suspend) a few host threads while the port reads or writes their guest
// register context, so nothing they do can land between a look at their HLE marker and the copy. Windows only. Host-tested with real threads
// (installer/tools/thread_hold_test.sh): an unheld copy tears, a held one never does.
//
// SuspendThread is asynchronous: GetThreadContext after it waits until the thread really stopped. While threads are held the caller must not take a lock
// one of them may hold (no allocation, no stdio): read tables, copy registers, then release.
#pragma once
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cstdint>

namespace jth {
constexpr int kMaxHold = 16;
struct Hold {
    HANDLE h[kMaxHold] = {};
    int n = 0;
    uint32_t failed = 0;   // threads that could not be held (OpenThread, SuspendThread or GetThreadContext failed)
    // Hold one host thread. False when it could not be held (it is then left running, nothing to release). The caller's own thread is never held.
    bool add(DWORD host_tid)
    {
        if (!host_tid || host_tid == GetCurrentThreadId() || n >= kMaxHold) { failed++; return false; }
        HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, host_tid);
        if (!t) { failed++; return false; }
        if (SuspendThread(t) == (DWORD)-1) { CloseHandle(t); failed++; return false; }
        CONTEXT c{}; c.ContextFlags = CONTEXT_CONTROL;
        if (!GetThreadContext(t, &c)) { ResumeThread(t); CloseHandle(t); failed++; return false; }   // not known to be stopped: not held
        h[n++] = t;
        return true;
    }
    void release()
    {
        for (int i = n - 1; i >= 0; i--) { ResumeThread(h[i]); CloseHandle(h[i]); h[i] = nullptr; }
        n = 0;
    }
    ~Hold() { release(); }
};
}  // namespace jth
#endif
