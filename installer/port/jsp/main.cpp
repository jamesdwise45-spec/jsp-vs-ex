/*
 * J-Stars Victory VS+ -- entry point (jsp.exe).
 *
 * Starts from the ps3recomp v0.18.0 project template (templates/project/main.cpp, MIT). Two blocks are from
 * jsp-vs-ex jstars/port/main.cpp (Tsamiuy, MIT), adapted to ps3recomp v0.18.0:
 *   - cellGame_init_from_paramsfo (real title id from the disc's PARAM.SFO)
 *   - the cellfs_add_path_mapping calls for /dev_hdd0 and /dev_flash (PS3_HDD0_ROOT, PS3_DEV_FLASH)
 * ENHANCEMENT: the disc/hdd0/flash folders can also be given as arguments (see usage), for launchers that
 * cannot set the environment (some launchers pass arguments only).
 * Left out for later: the VBLANK_QPC/VBLANK_THREAD frame clock, the debug console (jstars_debug.cpp), fibers
 * (jstars_fiber.cpp), game install (jstars_game.cpp), sysutil overrides (jstars_sysutil.cpp), the v0.15 default environment (VDEC_ALPHA, AUDIO_NBLOCK, ...), the sampler, SPU job registration.
 *
 * Original template header follows.
 *
 * ps3recomp game project -- entry point template.
 *
 * This is the runner. It boots a lifted title through the toolkit's PPU
 * scaffold: allocate the flat guest VM, load the PPU ELF named on the command
 * line, register the lifted function table and the HLE NID handlers, start a
 * frame clock, and dispatch the entry OPD.
 *
 * The scaffold does the work; nothing below reimplements it. ppu_load_elf,
 * ppu_recomp_register, ppu_hle_init, ppu_sysprx_register, ppu_fs_register,
 * lv2_init_syscalls and ppu_run all come from the toolkit, compiled into this
 * project from PS3RECOMP_DIR (see CMakeLists.txt). What is left here is the
 * part a port owns: which backend to present through, how the frame clock is
 * paced, and whatever diagnostics the title turns out to need.
 *
 * runtime/ppu/tests/boot_main.cpp in the toolkit is the same boot in its
 * fully-instrumented form -- crash filter, hang watchdog, guest-PC sampling
 * profiler. Read it when a boot goes wrong; copy from it what the title
 * needs. It is deliberately not what a fresh project starts with.
 *
 * The one part that IS duplicated from it is the frame clock below, because a
 * port is expected to change its pacing and a shared one would be the wrong
 * shape for that. It was copied faithfully, comments and all. If a pacing bug
 * is fixed in one of the two, look at the other.
 *
 * This builds on Windows, macOS and Linux. CI builds and runs it against the
 * boot smoke title on the last two, and compile-checks it against clang-cl on
 * the first (the toolkit's scaffold check).
 */

/* The lifter's generated header, which declares ppu_context and the function
 * table. It comes first: everything below is written against that struct. */
#include "ppu_recomp.h"

/* The Win32 names -- Sleep, GetTickCount64, CreateThread, InterlockedIncrement,
 * VirtualAlloc, the scalar typedefs -- from one place. On Windows this is a
 * passthrough to <windows.h>; off Windows the toolkit's shim supplies the same
 * names over pthreads and mmap, so the call sites below are written once. */
#include "win32_compat.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <sys/mman.h>   /* mmap: the guest arena, see alloc_guest_vm */
#endif

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>   /* the main thread's run loop, see run_guest */
#include <pthread.h>
#endif

#ifdef _WIN32
/* timeBeginPeriod: <windows.h> arrives with WIN32_LEAN_AND_MEAN set, which
 * excludes the multimedia timer API, so it is asked for by name -- and after
 * windows.h, since timeapi.h uses UINT. No shim exists off Windows because
 * there is nothing to shim: the 15.6 ms default timer granularity this works
 * around is a Windows problem. */
#include <timeapi.h>
#include "jsp_hitch.h"   /* jph::g_pipeline_counts (DIAGNOSTIC, the per-match pipeline counts) */
extern "C" void rsx_d3d12_pipeline_counts(long* warm, long* cold, double* cold_ms);   /* rsx_d3d12_backend.c, toolkit 2922 */
#endif

/* ---------------------------------------------------------------------------
 * What the scaffold gives this file
 * -----------------------------------------------------------------------*/
extern "C" {
uint32_t ppu_load_elf(const char* path);      /* ELF -> guest RAM, returns entry OPD */
extern int (*g_ppu_image_load_hook)(const uint8_t*,size_t);
int jsp_lod_bind_loaded_image(const uint8_t*,size_t);
void     ppu_recomp_register(void);           /* generated: lifted table -> address map */
void     ppu_hle_init(void);                  /* firmware import NID -> HLE handler */
void     ppu_sysprx_register(void);           /* boot-critical CRT (sys_initialize_tls, ...) */
void     ppu_fs_register(void);               /* cellFs over the real game directory */
void     lv2_init_syscalls(void);             /* the lv2 syscall table */
void     cellGame_init_from_paramsfo(const char* sfo_path);   /* libs/system/cellGame.c */
extern "C" void jsp_mp_init(const char* title_id);                /* feat_menu_pages.cpp: the disc's title id gates the two-page Main Menu */
extern "C" void jsp_hdtex_init(const char* disc_root, const char* title_id);   /* jsp_hdtex.cpp: the disc-locked HD texture pack (toolkit 7996) */
const char* cellGame_get_title_id(void);                     /* libs/system/cellGame.c: PARAM.SFO's TITLE_ID */
extern "C" void jsp_discord_start(void);   /* jsp_discord.cpp (ENHANCEMENT, Discord Rich Presence) */
void     jsp_mods_init(const char* vfs_root, const char* eboot, const char* title_id);   /* jsp_mods.cpp (ENHANCEMENT, the mods folder) */
void     cellfs_add_path_mapping(const char* ps3_prefix, const char* host_path);   /* libs/filesystem/cellFs.c */
int      ppu_run(uint32_t entry_opd, uint32_t stack_top);

/* This project's own: load whatever real system PRX modules the title needs
 * into guest RAM and register their exports. stubs.cpp has the empty version
 * a game with no lifted PRX wants. */
void     ps3_load_prx_modules(void);

extern const char* ppu_vfs_root;              /* host dir the PS3 mount points map into */
void     ps3_host_quit(const char* why);      /* cellSysutil.c: REQUEST_EXITGAME, then exit 0 */
void     jsp_net_quitting(void);              /* jsp_net_game.cpp: tells the other players at the after-match menu (no-op without rollback) */

/* sys_ppu_thread.c: the main thread's stack, as sys_ppu_thread_get_stack_information
 * reports it. Left at 0 it names VM_STACK_BASE, the first created thread's stack. */
extern uint32_t g_ppu_main_stack_addr;
extern uint32_t g_ppu_main_stack_size;

/* The status the guest handed to sys_process_exit. A title that exits that way
 * never returns through ppu_run, so this is only read on the path where the
 * entry function unwound instead. */
extern int     g_sys_process_exit_called;
extern int32_t g_sys_process_exit_code;

/* Host-provided symbols the runtime and the HLE libraries link against. */
uint8_t* vm_base = nullptr;
extern uint32_t ppu_vm_size;                  /* ppu_loader.cpp: the OOB guard */

/* Guest-callback dispatch. g_ps3_guest_caller is the hook the HLE runtime
 * calls back into recompiled code through -- cellSysutil events and the GCM
 * vblank/flip handlers. ppu_guest_call does the OPD -> dispatch. */
typedef void (*ps3_guest_caller_fn)(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t, uint64_t, uint64_t, uint64_t);
extern ps3_guest_caller_fn g_ps3_guest_caller;
uint64_t ppu_guest_call(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);

/* The GCM half of the frame clock. */
void     cellGcmTickVBlank(void);
void     cellGcm_fifo_kick_wait(unsigned ms);   /* idle wait, woken by a FIFO kick (cellGcmSys) */
void     cellGcmTickFlip(void);
int      cellGcm_take_flip_pending(void);
int      cellGcm_flip_ready(void);            /* a flip is waiting and the drain has executed it */
void     cellGcm_rsx_process_fifo(void);      /* drain get -> put */
unsigned cellGcm_flip_request_count(void);
}

/* ---------------------------------------------------------------------------
 * RSX present backend
 * -----------------------------------------------------------------------*/
/* D3D12 on Windows, Metal on Apple, and the null backend's headless software
 * path anywhere else -- the same selection runtime/host/host_posix.c and the
 * toolkit's boot harness make. All three expose the same three entry points,
 * so the frame clock below is backend-agnostic. */
#if defined(_WIN32)
extern "C" int  rsx_d3d12_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_d3d12_backend_present(void);
extern "C" int  rsx_d3d12_backend_pump_messages(void);
#  define rsx_backend_init    rsx_d3d12_backend_init
#  define rsx_backend_present rsx_d3d12_backend_present
#  define rsx_backend_pump    rsx_d3d12_backend_pump_messages
#  define RSX_BACKEND_NAME    "D3D12"
#elif defined(__APPLE__)
extern "C" int  rsx_metal_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_metal_backend_present(void);
extern "C" int  rsx_metal_backend_pump_messages(void);
#  define rsx_backend_init    rsx_metal_backend_init
#  define rsx_backend_present rsx_metal_backend_present
#  define rsx_backend_pump    rsx_metal_backend_pump_messages
#  define RSX_BACKEND_NAME    "Metal"
#else
extern "C" int  rsx_null_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_null_backend_present(void);
extern "C" int  rsx_null_backend_pump_messages(void);
#  define rsx_backend_init    rsx_null_backend_init
#  define rsx_backend_present rsx_null_backend_present
#  define rsx_backend_pump    rsx_null_backend_pump_messages
#  define RSX_BACKEND_NAME    "null (headless software)"
#endif

/* ---------------------------------------------------------------------------
 * Configuration
 * -----------------------------------------------------------------------*/
/* The flat VM must span every region the PS3 memory map uses, not just the
 * game image: sys_ppu_thread_create puts thread stacks at 0xD0000000, so a
 * smaller arena makes every spawned thread's stack access out of bounds. */
#define VM_SIZE       0x100010000ull   /* the full 32-bit guest space + a 64K guard */
#define STACK_TOP     0x0FF00000u      /* main-thread stack, below the 0x10000000 segment */
#define STACK_SIZE    0x00100000u      /* what the main thread is told it has */
#define WINDOW_WIDTH  1280
#define WINDOW_HEIGHT 720

/* ---------------------------------------------------------------------------
 * Frame clock
 * -----------------------------------------------------------------------*/
/* On real hardware the RSX raises a vblank interrupt about 60 times a second
 * and that is what drives the game's frame loop. With no RSX it is synthesized
 * here: a host thread calls cellGcmTickVBlank/TickFlip, which invoke the
 * handlers the guest registered, and drains the GCM FIFO. Without this the
 * title initialises, registers its handlers and then waits forever.
 *
 * The ticks are driven off real elapsed time rather than off how long present()
 * took. A hidden or occluded window makes present block hard, and pacing the
 * ticks behind it paces the whole game behind it. */
static volatile LONG g_frames_presented = 0;

/* Frames handed to the backend at a guest FLIP boundary -- one per frame the
 * guest actually finished. The presents made before the guest's first flip, so
 * a fresh window is not left blank through a long boot, carry no guest frame
 * and are deliberately not counted. */
extern "C" unsigned ppu_boot_frames_presented(void)
{
    return (unsigned)g_frames_presented;
}

static void present_guest_frame(void)
{
    rsx_backend_present();
    /* This thread increments and guest threads read, so interlocked rather
     * than a volatile ++, which on arm64 is neither atomic nor a fence. */
    InterlockedIncrement(&g_frames_presented);
}

#ifdef _WIN32
/* ENHANCEMENT (hybrid CPUs, test10): a laptop with 4 performance and 4 efficiency cores under Windows 10 (no Thread Director) ran every
 * CPU part of a frame about 3x slower than a desktop of the same single-thread speed (guest 48.6 vs 13.2 ms, FIFO drain 42 vs 14,
 * present 19 vs 10). The busy host threads opt out of EcoQoS (execution-speed power throttling) and the drawing threads run one step
 * above normal, like the title's high-priority PPU threads, so the scheduler does not leave them on an efficiency core or behind those.
 * HOST_PRIO=0 leaves priorities and execution-speed throttling at the Windows default (the timer opt-out stays). Host scheduling only:
 * no guest-visible value (clock, tick, input, game state) depends on it. */
static bool host_prio_on(void) { const char* e = getenv("HOST_PRIO"); return !(e && *e == '0'); }
/* SetThreadInformation(ThreadPowerThrottling) is a Windows 8+ declaration, looked up at run time like SetProcessInformation in main.
 * Values from processthreadsapi.h: ThreadPowerThrottling = 3, THREAD_POWER_THROTTLING_CURRENT_VERSION = 1, ..._EXECUTION_SPEED = 0x1. */
static bool thread_no_ecoqos(HANDLE t)
{
    struct { ULONG Version, ControlMask, StateMask; } ts = { 1u, 0x1u, 0u };   /* StateMask 0 = never throttle this thread */
    using SetThreadInfo = BOOL (WINAPI*)(HANDLE, int, LPVOID, DWORD);
    const auto set = (SetThreadInfo)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadInformation");
    return set && set(t, 3, &ts, (DWORD)sizeof ts);
}
/* One line: the cores per efficiency class (GetLogicalProcessorInformationEx, RelationProcessorCore = 0; Windows 7+, looked up at run
 * time; EfficiencyClass is the second byte of PROCESSOR_RELATIONSHIP, higher = faster, all equal on a non-hybrid CPU) and the power
 * source, so a support bundle shows a hybrid CPU or a laptop on battery. Parsed by offset: the struct's field names differ between SDKs. */
static void log_cpu_topology(void)
{
    using GetLpiEx = BOOL (WINAPI*)(int, void*, DWORD*);
    const auto get = (GetLpiEx)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetLogicalProcessorInformationEx");
    DWORD len = 0;
    unsigned char* buf = nullptr;
    if (get) { get(0, nullptr, &len); if (len) buf = (unsigned char*)malloc(len); }
    if (!buf || !get(0, buf, &len)) {
        fprintf(stderr, "[cpu] topology unavailable (error %lu)\n", (unsigned long)GetLastError());
        free(buf);
        return;
    }
    unsigned cores[256] = {}, threads[256] = {}, n_cores = 0, n_threads = 0;
    const DWORD ga = (DWORD)sizeof(ULONG_PTR) + 8;   /* GROUP_AFFINITY: KAFFINITY Mask, WORD Group, WORD Reserved[3] */
    for (DWORD off = 0; off + 8 <= len;) {
        DWORD rel, size;
        memcpy(&rel, buf + off, 4); memcpy(&size, buf + off + 4, 4);
        if (size < 8 || size > len - off) break;
        if (rel == 0 && size >= 8 + 24) {   /* PROCESSOR_RELATIONSHIP at +8: Flags, EfficiencyClass, Reserved[20], WORD GroupCount, GroupMask[] at +24 */
            const unsigned cls = buf[off + 9];
            WORD groups; memcpy(&groups, buf + off + 8 + 22, 2);
            unsigned lp = 0;
            for (DWORD g = 0; g < groups && 8 + 24 + (g + 1) * ga <= size; g++) {
                ULONG_PTR m; memcpy(&m, buf + off + 8 + 24 + g * ga, sizeof m);
                for (; m; m &= m - 1) lp++;
            }
            cores[cls]++; threads[cls] += lp; n_cores++; n_threads += lp;
        }
        off += size;
    }
    free(buf);
    char line[512]; size_t n = 0; int classes = 0;
    /* append, clamped: n never passes the buffer, a full line is cut, never overrun */
    auto add = [&](const char* fmt, auto... a) {
        if (n >= sizeof line - 1) return;
        const int k = snprintf(line + n, sizeof line - n, fmt, a...);
        if (k > 0) n += (size_t)k < sizeof line - n ? (size_t)k : sizeof line - 1 - n;
    };
    for (int c = 255; c >= 0; c--) if (cores[c]) classes++;
    add("[cpu] %u cores, %u logical processors: ", n_cores, n_threads);
    if (classes <= 1) add("%s", "one efficiency class reported (not hybrid, or Windows does not say)");
    else {
        add("%s", "HYBRID,");
        int rank = 0;   /* the fastest class is P; with 2 classes the other is E; with 3+ the rest are E1, E2, ... (E1 the faster) */
        for (int c = 255; c >= 0; c--) if (cores[c]) {
            char lab[16];
            if (rank == 0) snprintf(lab, sizeof lab, "P-cores");
            else if (classes == 2) snprintf(lab, sizeof lab, "E-cores");
            else snprintf(lab, sizeof lab, "E%d-cores", rank);
            add("%s %u %s (%u threads, class %d)", rank ? " +" : "", cores[c], lab, threads[c], c);
            rank++;
        }
    }
    SYSTEM_POWER_STATUS ps;
    if (GetSystemPowerStatus(&ps)) {   /* ACLineStatus 0 battery, 1 AC, 255 unknown; byte 3 (SystemStatusFlag, Windows 10+): 1 = battery saver on */
        const unsigned char saver = ((const unsigned char*)&ps)[3];
        if (ps.ACLineStatus == 1) add("%s", "; power: AC");
        else if (ps.ACLineStatus == 0) add("; power: BATTERY (%u %%)", (unsigned)ps.BatteryLifePercent);
        else add("%s", "; power: unknown");
        if (saver == 1) add("%s", ", battery saver ON");
    }
    fprintf(stderr, "%s\n", line);
}
#endif

extern "C" void jsp_stepper_hitch_outer(double present_ms, double drain_ms, double pump_ms);   /* jsp_stepper.cpp: DIAGNOSTIC (per-hitch line) */
extern "C" int jsp_hitch_diag_on(void);                                                         /* jsp_stepper.cpp: JSP_HITCH_DIAG, default 1 */
static double hz_qms(void) { LARGE_INTEGER f, c; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c); return (double)c.QuadPart * 1000.0 / (double)f.QuadPart; }
extern "C" int jsp_rollback_clock_turbo(int rsx_ok);   /* jsp_stepper.cpp (experimental rollback netcode, JSP_ROLLBACK=1 only): a rollback replay runs without the 60 Hz grid and presents nothing; 1 = this pass was handled */
static DWORD WINAPI frame_clock(LPVOID)
{
    const char* title = getenv("PS3_TITLE");
    if (!title || !*title) title = "J-Stars Victory VS+";   /* the launcher sets PS3_TITLE; scripted runs may not */

#ifdef _WIN32
    /* ENHANCEMENT (hybrid CPUs): this thread runs the FIFO drain and the frame prepare (and the whole present with PIPE=0). Set before
     * rsx_backend_init, so it holds from the first frame. */
    if (host_prio_on()) {
        const bool prio = SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL) != 0;
        const bool eco = thread_no_ecoqos(GetCurrentThread());
        fprintf(stderr, "[host] frame clock thread (FIFO drain, prepare): priority above normal %s, EcoQoS off %s\n", prio ? "ok" : "failed", eco ? "ok" : "failed");
    }
#endif
    int rsx_ok = (rsx_backend_init(WINDOW_WIDTH, WINDOW_HEIGHT, title) == 0);
    fprintf(stderr, "[rsx] %s backend init %s\n", RSX_BACKEND_NAME,
            rsx_ok ? "OK -- window open" : "FAILED");

    unsigned  last_flip = 0;
    ULONGLONG next_tick = GetTickCount64();

    /* VBLANK_QPC (on by default, VBLANK_QPC=0 = the old tick): the 60 Hz vblank/flip tick off
     * QueryPerformanceCounter at exactly 1000/60 ms, and the idle wait never runs past the next tick.
     * GetTickCount64 only advances in 15-16 ms steps, even with timeBeginPeriod(1), so with
     * `next_tick += 16` a tick fires late by up to a whole step or two fire in one burst; J-Stars waits
     * for a vblank after each flip request, so a frame ready in 30 ms often waited for a third vblank.
     * The idle wait is cellGcm_fifo_kick_wait (a guest fence wait or flush wakes it) instead of
     * Sleep(4). From the v0.15 port (jstars/port/main.cpp, VBLANK_QPC, default on there). */
    static int vqpc = -1;
    if (vqpc < 0) { const char* e = getenv("VBLANK_QPC"); vqpc = (e && *e == '0') ? 0 : 1; }
    LARGE_INTEGER qf, qn; QueryPerformanceFrequency(&qf); QueryPerformanceCounter(&qn);
    const double q_period = 1000.0 / 60.0;
    double q_next = (double)qn.QuadPart * 1000.0 / (double)qf.QuadPart;
    if (vqpc) fprintf(stderr, "[rsx] VBLANK_QPC: vblank tick from QPC, %.4f ms\n", q_period);

    int turbo_left = 0, turbo_reset = 0;
    int hz_lockstep = 0;   /* DIAGNOSTIC (per-hitch line): this pass came from the lockstep clock, so its outer cadence is timed part by part */
    for (;;) {
        hz_lockstep = 0;
        { const int tr = jsp_rollback_clock_turbo(rsx_ok);
          if (tr == 1) { turbo_left = 1; continue; }
          if (tr == 2) { turbo_left = 1; hz_lockstep = jsp_hitch_diag_on(); goto outer_cadence; } }   /* the lockstep clock of a rollback match: present / drain / pump below */
        if (turbo_left) {   /* leaving a replay: restart both clocks from now, or the grid fires its missed ticks in a burst */
            turbo_left = 0;
            QueryPerformanceCounter(&qn);
            q_next = (double)qn.QuadPart * 1000.0 / (double)qf.QuadPart + q_period;
            next_tick = GetTickCount64();
            last_flip = cellGcm_flip_request_count();   /* the replay's flips were taken, not presented: the first pass must not present a half-built frame as "new" */
            turbo_reset = 1;                            /* LATE_FLIP state (q_last_done, q_held) restarts too */
        }
        if (vqpc) {
            QueryPerformanceCounter(&qn);
            const double qms = (double)qn.QuadPart * 1000.0 / (double)qf.QuadPart;
            const double left = q_next - qms;
            unsigned w = left <= 0.0 ? 0u : (unsigned)(left + 0.999);
            if (w > 4) w = 4;
            /* LATE_FLIP (experiment 2026-11-13, default on, LATE_FLIP=0 off). J-Stars paces itself by the vblank ticks and
             * waits for a vblank after each flip. A frame that took a little over 33.3 ms had its flip completed by the
             * overdue tick as soon as the drain and the present were through, but the vblank the game waits for after
             * it only came with the next 60 Hz tick, so 36 ms of work ran at 20 fps. Two rules now:
             *   1. After a flip that completed off the 60 Hz grid (late: more than 33.3 + 1 ms since the last completed
             *      flip; or at the end of a hold, rule 2) the next vblank tick comes LATE_VBLANK_MS (default 2.5; 0 = a
             *      full period, the old way) later, and the tick clock continues from there.
             *   2. A flip never completes sooner than 33.3 ms after the previous one. A flip that is ready earlier is
             *      held and completed exactly when its 33.3 ms are up. Without this the extra vblanks of rule 1 let a
             *      light frame after a late one finish in 27-30 ms (the game counts vblanks), and the title demo read
             *      30.5-30.7 flips/s.
             * On-time frames keep the 60 Hz ticks. LATE_FLIP_DBG=1 logs 80 flip completions after 90 s. */
            static int late = -1, late_dbg = 0, q_held = 0;
            static double q_last_done = 0.0, late_vb = 2.5, q_t0 = 0.0;
            static unsigned n_late = 0, n_gate = 0, n_dbg = 0;
            const double q_gap = 2.0 * q_period;   /* one flip per 33.3 ms */
            if (turbo_reset) { turbo_reset = 0; q_last_done = 0.0; q_held = 0; }   /* after a rollback replay (JSP_STEP_TURBO) */
            if (late < 0) { const char* e = getenv("LATE_FLIP"); late = (e && *e == '0') ? 0 : 1;
                            const char* v = getenv("LATE_VBLANK_MS"); if (v && *v) late_vb = atof(v);
                            late_dbg = getenv("LATE_FLIP_DBG") != NULL; q_t0 = qms;
                            if (late) fprintf(stderr, "[rsx] LATE_FLIP: after a late flip the next vblank comes %.1f ms later; one flip per %.1f ms\n", late_vb > 0.0 ? late_vb : q_period, q_gap); }
            if (late && q_last_done > 0.0 && cellGcm_flip_ready()) {
                const double since = qms - q_last_done;
                const int gate_done = q_held && since >= q_gap;                      /* a held flip: its 33.3 ms are up */
                const int late_now = !q_held && left > 0.0 && since > q_gap + 1.0;   /* became ready between ticks, slot missed */
                if (gate_done || late_now) {
                    if (late_dbg && qms - q_t0 > 90000.0 && n_dbg < 80) { n_dbg++;
                        fprintf(stderr, "[LATEDBG] t=%.0f flip completed %s: %.1f ms since the last\n", qms - q_t0, gate_done ? "at the end of its hold" : "between ticks (late)", since); }
                    if (late_now) cellGcmTickVBlank();
                    cellGcmTickFlip();
                    q_last_done = qms; q_held = 0;
                    if (rsx_ok && cellGcm_take_flip_pending()) {
                        present_guest_frame();
                        last_flip = cellGcm_flip_request_count();
                    }
                    if (rsx_ok) cellGcm_rsx_process_fifo();
                    if (late_vb > 0.0) q_next = qms + late_vb;
                    else if (late_now) q_next = qms + q_period;
                    if (gate_done) { if ((++n_gate % 600) == 1) fprintf(stderr, "[rsx] LATE_FLIP: %u early flips held to 33.3 ms so far\n", n_gate); }
                    else if ((++n_late % 600) == 1) fprintf(stderr, "[rsx] LATE_FLIP: %u late flips so far\n", n_late);
                    goto outer_cadence;
                }
                if (q_held) {   /* wake when the hold is up, not at the next tick */
                    const double lh = q_gap - since;
                    if (lh <= 1.5) {   /* the last stretch on the clock itself: the kick wait counts whole milliseconds
                                        * (a held flip completed 0.7 ms late on average, 29.4 flips/s instead of 30.0) */
                        const double q_target = q_last_done + q_gap;
                        for (;;) {
                            QueryPerformanceCounter(&qn);
                            if ((double)qn.QuadPart * 1000.0 / (double)qf.QuadPart >= q_target) break;
                            YieldProcessor();
                        }
                        continue;      /* back to the top: the hold is up now */
                    }
                    const unsigned wh = (unsigned)(lh - 1.0);   /* whole milliseconds, ending 1-2 ms before the hold is up */
                    if (wh < w) w = wh;
                }
            }
            if (w) cellGcm_fifo_kick_wait(w);
            QueryPerformanceCounter(&qn);
            const double qnow = (double)qn.QuadPart * 1000.0 / (double)qf.QuadPart;
            int qfired = 0;
            while (qnow >= q_next && qfired < 240) {
                const int ready = cellGcm_flip_ready();
                const int held = late && ready && q_last_done > 0.0 && qnow - q_last_done < q_gap - 0.2;   /* rule 2 */
                const int fr = ready && !held;
                const int was_late = late && fr && q_last_done > 0.0 && qnow - q_last_done > q_gap + 1.0;
                if (held) q_held = 1;
                if (fr) {
                    if (late_dbg && qnow - q_t0 > 90000.0 && n_dbg < 80) { n_dbg++;
                        fprintf(stderr, "[LATEDBG] t=%.0f flip completed by a tick %.1f ms overdue: %.1f ms since the last%s\n", qnow - q_t0, qnow - q_next, qnow - q_last_done, was_late ? " (late)" : ""); }
                    q_last_done = qnow; q_held = 0;
                }
                cellGcmTickVBlank();
                if (!held) cellGcmTickFlip();
                if (rsx_ok && cellGcm_take_flip_pending()) {
                    present_guest_frame();
                    last_flip = cellGcm_flip_request_count();
                }
                if (rsx_ok) cellGcm_rsx_process_fifo();
                q_next += q_period;
                qfired++;
                if (was_late && late_vb > 0.0) {   /* rule 1: the vblank the game waits for after this flip comes soon */
                    q_next = qnow + late_vb;
                    if ((++n_late % 600) == 1) fprintf(stderr, "[rsx] LATE_FLIP: %u late flips so far\n", n_late);
                    break;
                }
            }
            if (qfired >= 240) q_next = qnow + q_period;   /* fell too far behind -- resync */
            goto outer_cadence;
        }
        {
        Sleep(4);
        ULONGLONG now = GetTickCount64();

        int fired = 0;
        while ((long long)(now - next_tick) >= 0 && fired < 240) {
            cellGcmTickVBlank();
            cellGcmTickFlip();
            /* Present a pending flip BEFORE draining any further. The flip
             * fires at a get==put frame boundary on the guest thread, so the
             * batch held right now is exactly the completed frame; presenting
             * after the drain races the guest's next-frame writes and shows a
             * mixed one. */
            if (rsx_ok && cellGcm_take_flip_pending()) {
                present_guest_frame();
                last_flip = cellGcm_flip_request_count();
            }
            /* Drain the FIFO every tick. This is what writes the RSX sync-fence
             * labels the game's per-frame logic blocks on, so it has to keep
             * advancing at 60 Hz even while present() throttles. */
            if (rsx_ok) cellGcm_rsx_process_fifo();
            next_tick += 16;             /* ~60 Hz */
            fired++;
        }
        if (fired >= 240) next_tick = now;   /* fell too far behind -- resync */
        }
outer_cadence:

        /* Drain at the outer cadence too, not only on the 16 ms tick: titles
         * fence every render pass on a label the drain writes, and one wave of
         * those at 16 ms apiece paces the guest into single-figure frame rates.
         * The real RSX writes them in microseconds. */
        if (rsx_ok) {
            const double hz0 = hz_lockstep ? hz_qms() : 0.0;
            if (cellGcm_take_flip_pending()) {
                present_guest_frame();
                last_flip = cellGcm_flip_request_count();
            }
            const double hz1 = hz_lockstep ? hz_qms() : 0.0;
            cellGcm_rsx_process_fifo();
            const double hz2 = hz_lockstep ? hz_qms() : 0.0;

            const int hz_pumped = rsx_backend_pump();
            const double hz3 = hz_lockstep ? hz_qms() : 0.0;
            if (hz_pumped != 0) {
                rsx_ok = 0;              /* window closed */
                /* ...so quit, as the console's Quit Game does, instead of
                 * leaving the game running with no window. */
                jsp_net_quitting();
                ps3_host_quit("window closed");
                continue;
            }
            /* Present on a guest flip. A present on a fixed clock can catch the
             * drain mid-frame and flash a partial one. Before the first flip
             * present freely, so the window is not blank during boot. */
            unsigned fc = cellGcm_flip_request_count();
            if (fc != last_flip) {
                present_guest_frame();
                last_flip = fc;
            } else if (fc == 0) {
                rsx_backend_present();
            }
            if (hz_lockstep) { const double hz4 = hz_qms(); jsp_stepper_hitch_outer((hz1 - hz0) + (hz4 - hz3), hz2 - hz1, hz3 - hz2); }
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * VFS root
 * -----------------------------------------------------------------------*/
/* Derive the directory holding PS3_GAME from the EBOOT path
 * <root>/PS3_GAME/USRDIR/EBOOT.elf -> <root>. $PS3_VFS_ROOT overrides. */
static char s_vfs_root[1024];

static void derive_vfs_root(const char* eboot)
{
    const char* env = getenv("PS3_VFS_ROOT");
    if (env && *env) { ppu_vfs_root = env; return; }

    strncpy(s_vfs_root, eboot, sizeof s_vfs_root - 1);
    for (char* p = s_vfs_root; *p; p++) if (*p == '\\') *p = '/';
    /* strip EBOOT.elf, USRDIR and PS3_GAME */
    for (int i = 0; i < 3; i++) { char* s = strrchr(s_vfs_root, '/'); if (s) *s = 0; }
    if (!s_vfs_root[0]) strcpy(s_vfs_root, ".");
    ppu_vfs_root = s_vfs_root;
}

/* ---------------------------------------------------------------------------
 * Guest VM
 * -----------------------------------------------------------------------*/
#ifdef _WIN32
/* Demand-paging for the flat VM: reserve the whole 4 GB guest space, which
 * costs no commit, and commit each 64 KB page on first access. Every 32-bit
 * guest offset is then valid, so a garbage guest pointer reads zero instead of
 * killing the process. Faults outside the arena fall through untouched. */
static LONG WINAPI vm_commit_veh(EXCEPTION_POINTERS* ep)
{
    if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) {
        ULONG_PTR fault = ep->ExceptionRecord->ExceptionInformation[1];
        uintptr_t base  = (uintptr_t)vm_base;
        if (vm_base && fault >= base && fault < base + VM_SIZE) {
            void* page = (void*)(fault & ~(uintptr_t)0xFFFF);
            if (VirtualAlloc(page, 0x10000, MEM_COMMIT, PAGE_READWRITE))
                return EXCEPTION_CONTINUE_EXECUTION;
        }
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
#endif

extern "C" uint8_t* jsp_rollback_reserve_guest(size_t size);   /* jsp_rollback.cpp: the write-watched reservation of the rollback snapshot (JSP_ROLLBACK=1), else nullptr */
extern "C" void jsp_rollback_after_table(void);                  /* jsp_rollback.cpp: the rollback stepper and session hooks (JSP_ROLLBACK=1 only) */
static bool alloc_guest_vm(void)
{
#ifdef _WIN32
    AddVectoredExceptionHandler(1, vm_commit_veh);
    vm_base = jsp_rollback_reserve_guest(VM_SIZE);
    if (!vm_base) vm_base = (uint8_t*)VirtualAlloc(NULL, VM_SIZE, MEM_RESERVE, PAGE_READWRITE);
    ppu_vm_size = 0;              /* the whole space is backed; no OOB guard needed */
#else
    /* No vectored exception handlers off Windows, so the arena is mapped up
     * front and lazily backed by the OS: only pages the title touches cost
     * anything. It spans the whole 32-bit space plus the guard, as on Windows.
     * It used to stop below 0xE0000000, but the raw SPU windows (local store
     * and problem-state registers, runtime/spu/spu_raw.c) live from there up.
     * Every load and store a title made into one was reported as an
     * out-of-bounds access and dropped, so a raw SPU was never loaded or
     * started, and sys_raw_spu_create, which clears the registers through
     * vm_base directly, wrote past the end of the mapping. With the whole
     * space backed, ppu_vm_size 0 also gives the loader's bounds check the
     * one-compare fast path Windows already has.
     *
     * mmap, not calloc: vm_commit() hands vm_base + addr to mprotect, which
     * takes page-aligned addresses only. glibc serves an allocation this big
     * from its own mmap chunk and returns a pointer 16 bytes past the page
     * start, so every commit failed with EINVAL and sys_memory_allocate
     * answered ENOMEM to every call. mmap's base is page-aligned and zeroed. */
    void* p = mmap(NULL, VM_SIZE, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    vm_base = (p == MAP_FAILED) ? nullptr : (uint8_t*)p;
    ppu_vm_size = 0;              /* the whole space is backed; no OOB guard needed */
#endif
    return vm_base != nullptr;
}

/* ---------------------------------------------------------------------------
 * cellGcmSetDefaultCommandBuffer (NID 0xBC982946)
 *
 * Adapted from this repository's v0.15 port (jstars/port/stubs.cpp, gcm_set_default_command_buffer).
 * libgcm points gCellGcmCurrentContext back at the default context cellGcmInit built, so the
 * inline command writes that follow go to the default ring. The runtime only zeroes a host
 * struct (and its opt-in GCM_DEFAULT_CTX_REPOINT also rewinds the default context, which
 * J-Stars, calling this three times a frame, does not survive). Repoint only, no rewind.
 *   gCellGcmCurrentContext = 0x0096E12C (ctx_out given to _cellGcmInitBody)
 * Both addresses come from the runtime (cellGcm_context_slot_ea / cellGcm_default_context_ea,
 * patch 2001) rather than being hard-coded as in v0.15.
 * -----------------------------------------------------------------------*/
extern "C" void ps3_hle_register_ctx(uint32_t nid, const char* name, void (*fn)(ppu_context*));
extern "C" uint32_t cellGcm_default_context_ea(void);
extern "C" uint32_t cellGcm_context_slot_ea(void);
static void gcm_set_default_command_buffer(ppu_context* ctx)
{
    const uint32_t ctx_out = cellGcm_context_slot_ea(), default_ctx = cellGcm_default_context_ea();
    if (ctx_out && default_ctx)
        vm_write32(ctx_out, default_ctx);
    ctx->gpr[3] = 0;   /* CELL_OK */
}

/* ---------------------------------------------------------------------------
 * Main
 * -----------------------------------------------------------------------*/
static void harness_guest_caller(uint32_t opd, uint64_t a0, uint64_t a1,
                                 uint64_t a2, uint64_t a3, uint64_t a4,
                                 uint64_t a5, uint64_t a6, uint64_t a7)
{
    ppu_guest_call(opd, a0, a1, a2, a3, a4, a5, a6, a7);
}

/* ---------------------------------------------------------------------------
 * Running the guest
 * -----------------------------------------------------------------------*/
#if defined(__APPLE__)
/* AppKit only runs on the process's main thread. The Metal backend creates
 * its window and pumps its events with dispatch_sync onto the main queue
 * when it is called from any other thread, as it is from the frame clock.
 * With the guest on the main thread nothing ever serviced that queue: the
 * frame clock blocked in its first rsx_backend_init, no vblank or flip was
 * ever delivered and the FIFO never drained. A title that waits for a flip
 * hangs there. So the guest runs on a thread of its own, with the same
 * 256 MB host stack every guest thread gets (sys_ppu_thread.c), and the
 * main thread turns the run loop until ppu_run returns. Headless runs never
 * touch the main queue, which is why CI does not see the difference. */
struct guest_run { uint32_t entry, stack_top; int rc; volatile int done; };

static void* guest_thread(void* arg)
{
    guest_run* g = (guest_run*)arg;
    g->rc = ppu_run(g->entry, g->stack_top);
    __atomic_store_n(&g->done, 1, __ATOMIC_RELEASE);
    CFRunLoopStop(CFRunLoopGetMain());
    return nullptr;
}

static int run_guest(uint32_t entry, uint32_t stack_top)
{
    static guest_run g;
    g.entry = entry; g.stack_top = stack_top; g.rc = 0; g.done = 0;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256u * 1024u * 1024u);
    pthread_t th;
    int err = pthread_create(&th, &attr, guest_thread, &g);
    pthread_attr_destroy(&attr);
    if (err != 0) {
        fprintf(stderr, "[boot] could not start the guest thread (%d)\n", err);
        return -1;
    }
    /* Short slices: CFRunLoopStop only ends a run that is already going. */
    while (!__atomic_load_n(&g.done, __ATOMIC_ACQUIRE))
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
    pthread_join(th, nullptr);
    return g.rc;
}
#else
static int run_guest(uint32_t entry, uint32_t stack_top) { return ppu_run(entry, stack_top); }
#endif

/* Arguments after the ELF: --disc DIR (folder holding PS3_GAME, read-only), --hdd0 DIR (writable folder for
 * /dev_hdd0), --flash DIR (dev_flash, read-only). They set the same environment the runtime reads
 * (PS3_VFS_ROOT, PS3_HDD0_ROOT, PS3_DEV_FLASH); an argument wins over the environment. ENHANCEMENT. */
static int parse_paths(int argc, char** argv)
{
    static const struct { const char* flag; const char* var; } opts[] = {
        { "--disc", "PS3_VFS_ROOT" }, { "--hdd0", "PS3_HDD0_ROOT" }, { "--flash", "PS3_DEV_FLASH" } };
    for (int i = 2; i < argc; i++) {
        bool known = false;
        for (auto& o : opts) {
            if (strcmp(argv[i], o.flag) != 0) continue;
            known = true;
            if (i + 1 >= argc) { fprintf(stderr, "ERROR: %s needs a folder\n", o.flag); return -1; }
            static char buf[3][1100]; static int n = 0;
            snprintf(buf[n], sizeof buf[n], "%s=%s", o.var, argv[++i]);
#ifdef _WIN32
            _putenv(buf[n]);
#else
            putenv(buf[n]);
#endif
            n++;
            break;
        }
        /* --env NAME=VALUE: set a runtime switch (the RT_*, VP_*, RSX_* probes) without a shell prefix.
         * ENHANCEMENT. */
        if (!known && strcmp(argv[i], "--env") == 0 && i + 1 < argc) {
            static char ebuf[16][512]; static int en = 0;
            if (en < 16) {
                snprintf(ebuf[en], sizeof ebuf[en], "%s", argv[++i]);
#ifdef _WIN32
                _putenv(ebuf[en]);
#else
                putenv(ebuf[en]);
#endif
                en++;
                continue;
            }
        }
        if (!known) { fprintf(stderr, "ERROR: unknown argument %s\n", argv[i]); return -1; }
    }
    return 0;
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        printf("usage: %s <EBOOT.elf> [--disc DIR] [--hdd0 DIR] [--flash DIR]\n", argv[0]);
        return 2;
    }
    if (parse_paths(argc, argv) != 0) return 2;

#ifdef _WIN32
#pragma comment(lib, "winmm.lib")
    /* 1 ms timer resolution. The default granularity is about 15.6 ms, which
     * inflates every shorter wait the title makes and throttles the whole
     * thing. POSIX timers are already fine-grained. */
    const bool timer_ok = timeBeginPeriod(1) == 0;   /* TIMERR_NOERROR */
    const bool hprio = host_prio_on();
    int eco_ok = -1, tr_ok = -1;   /* -1 not tried, 0 failed, 1 ok */
    {   /* Windows 11 drops a process's timer resolution back to ~15.6 ms while its window is covered or minimized (power throttling), so every
         * Sleep(1) of the game and of the rollback gate would take a whole timer tick. Opt out of that (the call fails harmlessly on older Windows). */
        /* Looked up at run time: SetProcessInformation and its power-throttling types are Windows 8+/10+ declarations, missing
         * from the headers at the toolkit's default _WIN32_WINNT (the CI syntax check). Values from processthreadsapi.h:
         * ProcessPowerThrottling = 4, PROCESS_POWER_THROTTLING_CURRENT_VERSION = 1, ..._IGNORE_TIMER_RESOLUTION = 0x4. */
        /* ENHANCEMENT (hybrid CPUs): first ..._EXECUTION_SPEED = 0x1, the EcoQoS opt-out, unless HOST_PRIO=0 (see host_prio_on). Two calls:
         * IGNORE_TIMER_RESOLUTION is Windows 11 only, and Windows 10 refuses a mask that names it, which would lose the EcoQoS opt-out on the
         * Windows 10 hybrid laptops this is for. StateMask 0 = never throttle. */
        struct PT { ULONG Version, ControlMask, StateMask; };
        using SetProcInfo = BOOL (WINAPI*)(HANDLE, int, LPVOID, DWORD);
        if (const auto set = (SetProcInfo)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetProcessInformation")) {
            if (hprio) { PT pt = { 1u, 0x1u, 0u }; eco_ok = set(GetCurrentProcess(), 4, &pt, (DWORD)sizeof pt) != 0; }
            PT pt = { 1u, 0x4u, 0u };
            tr_ok = set(GetCurrentProcess(), 4, &pt, (DWORD)sizeof pt) != 0;
        }
    }
    /* ENHANCEMENT (hybrid CPUs): what was applied, in one line, and the CPU topology. The audio mix thread is unchanged: it raises itself
     * to time-critical with MMCSS "Pro Audio" (toolkit cellAudio.c) and waits on the device event, and the 1 ms timer above covers its
     * Sleep(1) and short timeouts. */
    auto res = [](int r) { return r < 0 ? "not tried" : r ? "ok" : "failed"; };
    fprintf(stderr, "[host] timer 1 ms %s; process EcoQoS (execution speed) off: %s; timer-resolution throttling off: %s%s; HOST_PRIO %s\n",
            timer_ok ? "ok" : "FAILED", hprio ? res(eco_ok) : "no (HOST_PRIO=0)", res(tr_ok), tr_ok == 0 ? " (Windows 10: expected)" : "",
            hprio ? "on: frame clock and PIPE threads above normal, EcoQoS off (own lines follow)" : "=0: Windows default thread priorities and EcoQoS");
    log_cpu_topology();
    jph::g_pipeline_counts = rsx_d3d12_pipeline_counts;   /* DIAGNOSTIC (toolkit 2922): pipelines warm / cold on the per-match [perf] hitch causes line */
    setvbuf(stdout, NULL, _IONBF, 0);   /* unbuffered: do not lose prints on a kill */
    /* from jsp-vs-ex jstars/port/main.cpp: sound with a 16-block cellAudio ring (the game asks for 8) and CRI
     * keeping 12 blocks (64 ms) ahead instead of 5, which rides out the late ticks of its sound server (v0.15:
     * 12% of blocks silent -> 0%). Set in the environment to override; CRI_LEAD=0 keeps CRI's own lead. */
    if (!getenv("AUDIO_NBLOCK")) _putenv("AUDIO_NBLOCK=16");
    if (!getenv("CRI_LEAD")) _putenv("CRI_LEAD=12");
    /* FIX (testers, test6 "choppy sound all fight"): the tick-locked fight audio (patches 3007/3008) hides the game's own ~76 ms hitches only with a
     * deeper reserve and a faster refill: a 200 ms device, a 90 ms cushion and up to 3.1% rate control (measured on a real device: 1 of 11 typical
     * hitches concealed instead of 11 of 11, about 30 ms more audio delay in online fights; menus and offline keep PS3_AUDIO_BUF_MS). Set to override.
     * test11: the device opens with 300 ms for the lock (was 200). The delay is the cushion's (still 90 ms), not the device's: the bigger device
     * leaves room for toolkit patch 3010's faster refill (up to 6.25 % while concealed time is owed) and lets AUDIO_LOCK_CUSHION_MS go up to 240
     * in play_settings.txt (a burst must still fit on top: buffer - 9 blocks). With AUDIO_LOCK_REFILL=0 (3010 off) it stays 200, so that A/B is the
     * 3009 sound as it was (review). */
    { const char* rf = getenv("AUDIO_LOCK_REFILL"); const bool refill_off = rf && rf[0] == '0' && rf[1] == 0;
      if (!getenv("AUDIO_LOCK_BUF_MS") || !*getenv("AUDIO_LOCK_BUF_MS")) _putenv(refill_off ? "AUDIO_LOCK_BUF_MS=200" : "AUDIO_LOCK_BUF_MS=300"); }
    if (!getenv("AUDIO_LOCK_CUSHION_MS") || !*getenv("AUDIO_LOCK_CUSHION_MS")) _putenv("AUDIO_LOCK_CUSHION_MS=90");
    if (!getenv("AUDIO_LOCK_DRC") || !*getenv("AUDIO_LOCK_DRC")) _putenv("AUDIO_LOCK_DRC=8");
    /* the opening movie: J-Stars asks the decoder for alpha 0 (cellVdec VDEC_ALPHA; =-1 keeps the game's 0) */
    if (!getenv("VDEC_ALPHA")) _putenv("VDEC_ALPHA=255");
#else
    setenv("AUDIO_NBLOCK", "16", 0);
    setenv("CRI_LEAD", "12", 0);
    { const char* rf = getenv("AUDIO_LOCK_REFILL"); setenv("AUDIO_LOCK_BUF_MS", rf && rf[0] == '0' && rf[1] == 0 ? "200" : "300", 0); }
    setenv("AUDIO_LOCK_CUSHION_MS", "90", 0);
    setenv("AUDIO_LOCK_DRC", "8", 0);
    setenv("VDEC_ALPHA", "255", 0);
#endif

    printf("=== jsp (J-Stars Victory VS+, ps3recomp v0.19.0) ===\n");

    if (!alloc_guest_vm()) {
        fprintf(stderr, "ERROR: could not allocate the guest address space\n");
        return 1;
    }

    g_ppu_image_load_hook = jsp_lod_bind_loaded_image;
    uint32_t entry = ppu_load_elf(argv[1]);
    if (!entry) {
        fprintf(stderr, "ERROR: could not load %s\n", argv[1]);
        return 1;
    }

    derive_vfs_root(argv[1]);
    printf("[boot] VFS root: %s\n", ppu_vfs_root);

    /* from jsp-vs-ex jstars/port/main.cpp (Tsamiuy, MIT), adapted to ps3recomp v0.18.0:
     * the real title id from the disc's PARAM.SFO (the VFS root holds PS3_GAME). */
    {
        char sfo[1100];
        snprintf(sfo, sizeof sfo, "%s/PS3_GAME/PARAM.SFO", ppu_vfs_root);
        cellGame_init_from_paramsfo(sfo);
    }

    /* from jsp-vs-ex jstars/port/main.cpp (Tsamiuy, MIT), adapted to ps3recomp v0.18.0:
     * libs/filesystem/cellFs.c (cellFsRename and friends) keeps its own mount table, defaulting /dev_hdd0 to
     * ./gamedata/dev_hdd0 -- not where ppu_fs (cellFsOpen) puts it. Point both at the same host directories. */
    {
        static char hdd0[1100], flash[1100];
        const char* h = getenv("PS3_HDD0_ROOT");
        /* The savedata/trophy root (PS3_GAMEDATA_ROOT) defaults to "<hdd0>_gamedata" next to the hdd0 folder
         * (ASSUMPTION: a sibling name, not inside hdd0), else saves land in the cwd and vanish per run. An explicit
         * env value wins. */
        if (h && *h && !(getenv("PS3_GAMEDATA_ROOT") && *getenv("PS3_GAMEDATA_ROOT"))) {
            static char gd[1200], envbuf[1300];
            size_t n = strlen(h);
            while (n > 1 && (h[n-1] == '/' || h[n-1] == '\\')) n--;
            snprintf(gd, sizeof gd, "%.*s_gamedata", (int)n, h);
            snprintf(envbuf, sizeof envbuf, "PS3_GAMEDATA_ROOT=%s", gd);
            _putenv(envbuf);
            printf("[jsp] PS3_GAMEDATA_ROOT defaulted to %s\n", gd);
        }
        const char* fl = getenv("PS3_DEV_FLASH");
        if (h && *h)   { snprintf(hdd0, sizeof hdd0, "%s/", h);    cellfs_add_path_mapping("/dev_hdd0/", hdd0); }
        if (fl && *fl) { snprintf(flash, sizeof flash, "%s/", fl); cellfs_add_path_mapping("/dev_flash/", flash); }
    }

    /* ENHANCEMENT (the mods folder, jsp_mods.cpp): reads mods.txt (JSP_MODS_LIST) and serves the planned CPK archives through the cellFs
     * virtual-file hook; with no list or JSP_MODS=0 it registers nothing. Before the PPU table and jsp_rollback_after_table: the rollback
     * build word folds in the mod set, and a gameplay set switches the game's own online off before the guest can start it. */
    jsp_mods_init(ppu_vfs_root, argv[1], cellGame_get_title_id());
    jsp_mp_init(cellGame_get_title_id());   /* ENHANCEMENT (feat_menu_pages.cpp): the disc decides whether the two-page Main Menu runs, before the menu is set up */
    jsp_hdtex_init(ppu_vfs_root, cellGame_get_title_id());   /* ENHANCEMENT (HD textures P3, jsp_hdtex.cpp): HD_TEXTURES=0 off; checks the pack against the disc on its own thread */
    jsp_discord_start();   /* ENHANCEMENT (Discord Rich Presence, jsp_discord.cpp): JSP_DISCORD=0 turns it off */

    ppu_recomp_register();   /* lifted function table -> address map */
    ps3_load_prx_modules();  /* this game's lifted system PRX, if it has any */
    jsp_rollback_after_table();   /* after ppu_recomp_register and the PRX overrides, or the table registration overwrites its hooks */
    ppu_hle_init();          /* firmware import NID -> HLE handlers */
    ps3_hle_register_ctx(0xBC982946u, "cellGcmSetDefaultCommandBuffer", gcm_set_default_command_buffer);
    ppu_sysprx_register();   /* boot-critical CRT */
    ppu_fs_register();       /* cellFs over the game directory */
    lv2_init_syscalls();     /* the lv2 syscall table */

    /* Install the guest-callback hook, then start the frame clock. It no-ops
     * until the title registers its vblank and flip handlers during init. */
    g_ps3_guest_caller = harness_guest_caller;
    CreateThread(NULL, 4u * 1024 * 1024, frame_clock, NULL, 0, NULL);

    printf("\n[boot] dispatching entry OPD 0x%08X (stack top 0x%08X)\n\n",
           entry, STACK_TOP);

    /* A title that reads its own stack bounds (to find data its parent left
     * below the top, say) gets the stack it really runs on. */
    g_ppu_main_stack_addr = STACK_TOP - STACK_SIZE;
    g_ppu_main_stack_size = STACK_SIZE;

    int rc = run_guest(entry, STACK_TOP);
    printf("\n[boot] ppu_run returned %d (entry function unwound)\n", rc);

    /* A title that called sys_process_exit never reaches this line: that path
     * ends in the host exit(). Getting here means the entry function returned
     * instead, so hand back the status the guest published if it published
     * one. Returning a hardcoded 0 would report success for a run that never
     * got anywhere. */
    return g_sys_process_exit_called ? (int)g_sys_process_exit_code : 0;
}
