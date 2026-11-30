// ENHANCEMENT (HD textures P3): the disc-locked HD texture pack. main.cpp calls jsp_hdtex_init() once the disc's title id is known,
// before the renderer starts. With HD_TEXTURES=0 (the settings window's "HD textures" box unticked), with no pack in
// <install>\hdtex\, or with the dev folder TEX_HD_DIR set, nothing is opened and the toolkit's texture path costs nothing extra.
// Otherwise a thread opens the pack (installer/port/jsp/jsp_hdpak.h: the disc's three art CPKs key it through CNG) while the game
// boots, and the toolkit's loader threads (patch 7996, rsx_texpack.h: g_hdtex_provider) read and decrypt the textures the game asks
// for. Display only: the pack never writes guest memory, never delays a frame (the original is drawn until a replacement is
// ready) and is not part of the synchronized session settings (jsp_session_registry.h kLocalOnly), so peers with and without it
// stay in sync and the fight hash is the same.
// Status: one "[hdtex] ..." line in play_stderr.txt and game\run\hdtex_status.txt (line 1 = the line `jsp-launcher.exe
// --hdtex-status` prints, then state=, pack=, textures=, title=).
#ifdef _WIN32
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "jsp_hdpak.h"

extern "C" {
// Must match rsx_texpack.h (toolkit patch 7996).
struct hdtex_provider {
    int (*wait_open)(void);
    void (*entry)(int i, uint64_t* hash, uint32_t* w, uint32_t* h, uint32_t* fmt);
    uint8_t* (*load)(int i, size_t* n, const char** why);
    const char* name;
};
extern const hdtex_provider* g_hdtex_provider;
void jsp_hdtex_init(const char* disc_root, const char* title_id);
}

namespace {
jhp_pack g_pack;
HANDLE g_ready;                 // set when the open has finished (either way)
volatile LONG g_count;          // entries, once open
char g_disc[1100], g_title[16], g_dir[1100];

void write_status(int st)
{
    char line[400];
    jhp_status_line(&g_pack, st, line, sizeof line);
    std::fprintf(stderr, "[hdtex] %s\n", line);
    if (FILE* f = std::fopen("hdtex_status.txt", "w")) {
        std::fprintf(f, "%s\nstate=%s\npack=%u.%u.%u\ntextures=%u\ntitle=%s\n", line, jhp_state_name(st), g_pack.ver[0], g_pack.ver[1],
                     g_pack.ver[2], st == JHP_ON ? (unsigned)g_pack.count : 0u, g_pack.title[0] ? g_pack.title : g_title);
        std::fclose(f);
    }
}

DWORD WINAPI open_main(LPVOID)
{
    const ULONGLONG t0 = GetTickCount64();
    const int st = jhp_open(&g_pack, g_dir, g_disc, g_title[0] ? g_title : nullptr);
    if (st == JHP_ON) InterlockedExchange(&g_count, (LONG)g_pack.count);
    write_status(st);
    std::fprintf(stderr, "[hdtex] pack check took %llu ms\n", (unsigned long long)(GetTickCount64() - t0));
    SetEvent(g_ready);
    return 0;
}

int p_wait_open(void) { WaitForSingleObject(g_ready, INFINITE); return (int)g_count; }
void p_entry(int i, uint64_t* hash, uint32_t* w, uint32_t* h, uint32_t* fmt) { jhp_entry(&g_pack, (uint32_t)i, hash, w, h, fmt, nullptr); }
uint8_t* p_load(int i, size_t* n, const char** why) { uint8_t* b = nullptr; return jhp_load(&g_pack, (uint32_t)i, &b, n, why) ? b : nullptr; }
const hdtex_provider k_provider = { p_wait_open, p_entry, p_load, "HD texture pack" };
}  // namespace

extern "C" void jsp_hdtex_init(const char* disc_root, const char* title_id)
{
    std::snprintf(g_disc, sizeof g_disc, "%s", disc_root ? disc_root : "");
    std::snprintf(g_title, sizeof g_title, "%s", title_id ? title_id : "");
    const char* e = std::getenv("HD_TEXTURES");
    if (e && *e == '0') { write_status(JHP_OFF); return; }
    if (const char* d = std::getenv("TEX_HD_DIR"); d && *d) {   // the dev folder (toolkit 7995) wins; the pack is not opened
        std::fprintf(stderr, "[hdtex] TEX_HD_DIR is set: the HD texture pack is not opened\n");
        return;
    }
    char exe[MAX_PATH]; GetModuleFileNameA(nullptr, exe, sizeof exe);   // <install>\game\jsp.exe -> <install>\hdtex
    for (int k = 0; k < 2; k++) if (char* s = std::strrchr(exe, '\\')) *s = 0;
    std::snprintf(g_dir, sizeof g_dir, "%s\\hdtex", exe);
    char base[600];
    if (!jhp_find(g_dir, base, sizeof base)) { write_status(JHP_NOT_INSTALLED); return; }   // no pack: nothing runs, zero cost
    g_ready = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    HANDLE th = g_ready ? CreateThread(nullptr, 0, open_main, nullptr, 0, nullptr) : nullptr;
    if (!th) { std::fprintf(stderr, "[hdtex] could not start the pack check: original textures\n"); return; }
    SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL);
    CloseHandle(th);
    g_hdtex_provider = &k_provider;   // before the renderer's first texture; the loader waits for the check
}
#else
extern "C" void jsp_hdtex_init(const char*, const char*) {}
#endif
