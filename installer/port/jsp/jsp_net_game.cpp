// jsp_net_game.cpp -- ENHANCEMENT (EXPERIMENTAL rollback netcode): the game-side glue of the rollback session. OPT-IN: JSP_ROLLBACK=1; with the switch unset
// nothing is installed and nothing changes (the hooks below are never registered). Built with the vendored GekkoNet (gekkonet/, JSP_ROLLBACK_BUILD); without
// JSP_ROLLBACK_BUILD this file is an inert stub. What has run and the known limits: docs/ROLLBACK.md.
// Game-specific; the game-independent logic is in jsp_net_glue.h, jsp_net_session.h, jsp_net_m2_link.h and the settings handshake's jsp_session_*.h.
//
// Switches (JSP_ROLLBACK=1 sets sensible defaults for the snapshot ring, the fight hash and the canonical pad hook before main(); the player never sets those):
//   JSP_ROLLBACK=1            opt-in (any non-zero value: not empty, first character not '0')
//   JSP_ROLLBACK_LISTEN=PORT  host: bind this UDP port and wait for one client (direct-IP host). The in-game Online page (Port Settings - Online: Netcode = Rollback, Role,
//   JSP_ROLLBACK_JOIN=IP:PORT client: join that host (direct-IP join).      Port / Host address, jsp_net_online.h) writes these keys to play_settings.txt; the launcher turns them into
//                             environment variables at the next start (a variable set by hand does the same; the file line wins over an inherited variable, as for every key).
//                             Rollback and the game's own online (PS3_NET_ONLINE) both on: refused before main(), neither runs (docs/ROLLBACK.md).
//   JSP_ROLLBACK_BENCH=N      ENHANCEMENT (test tooling): instead of LISTEN / JOIN, a local stress session rolls the fight back N (1..8) ticks every tick and logs the cost
//                             ([bench] lines, start_bench / bench_iteration); JSP_ROLLBACK_RECORD=1 saves each match's replay (save_replay). docs/ROLLBACK.md
//   JSP_ROLLBACK_BADGE=1      ENHANCEMENT (display, opt-in): the status badge "Rollback | path | delay Nf | last Mf" in the top-left corner while the session
//                             runs, and a "[net] status:" line every 30 s and at the end (jsp_net_badge.h; docs/ROLLBACK.md)
//   JSP_ROLLBACK_ALLOW_DEBUG=1  test tooling only (WORKAROUND to replace): the handshake's debug-switch refusal is off (the two-instance test runs the auto-pilot route; both peers need the same fight
//                             seed until the host's plan seed is applied to the game, see the doc). It also lets the test switches apply (jsp_net_debug_gate.h: JSP_NET_LINK,
//                             JSP_AUDIO_TICKLOCK, JSP_NET_CRI_LOCK, JSP_NET_GUEST_CLOCK, JSP_NET_THREAD_REGS, JSP_ROLLBACK_LIMITED_SAVING, JSP_ROLLBACK_START); without it they are ignored
//   JSP_ROLLBACK_PICK=1       ENHANCEMENT (experimental, default 0 until a mapping run proves the game side; see "after the match" below and the TODO-MAPPING
//                             notes): on a native-room link of 2 players (the 4-player mesh is not in this build), the after-match prompt (Fight again / Select character / Leave),
//                             the pick round and the roster write at the battle builder (jsp_net_pick_flow.h, jsp_net_native.cpp). Every player needs it: the PCs agree
//                             on it over the link (FIX pick7, the switch handshake), and with it off on one PC the menu stays off on both (logged).
// Flow: settings handshake on a pump thread (starts at once; survives scene loads) -> Started -> at the first fight tick the session starts: GekkoNet session,
// stepper (frame base = that tick), snapshot ring as save/load (jsp_snapshot_ext_*), canonical pad table, handover() of the handshake on both sides.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "jsp_net_lobby.h"   // ENHANCEMENT (lobby): jsp_net_lobby_open / close at runtime

#ifndef JSP_ROLLBACK_BUILD
extern "C" int jsp_net_lobby_open(const JspLobbyCfg*) { return 0; }
extern "C" void jsp_net_lobby_close(void) {}
extern "C" void jsp_net_quitting(void) {}
extern "C" const char* jsp_net_lobby_reason(void) { return "this build has no rollback netcode"; }
extern "C" int jsp_net_lobby_phase(void) { return 0; }
extern "C" int jsp_net_match_begin(void) { return 0; }
extern "C" void jsp_net_match_end(void) {}
extern "C" unsigned jsp_net_match_index(void) { return 0; }
extern "C" void jsp_net_game_install(void) {}
extern "C" void jsp_net_env_part(int) {}
extern "C" int jsp_net_notice(char*, int, char*, int) { return 0; }
extern "C" unsigned jsp_net_notice_gen(void) { return 0; }
extern "C" int jsp_net_presence(int* players, int* host) { *players = 0; *host = 0; return 0; }
extern "C" unsigned long long jsp_net_presence_room(char* server, int sn) { if (server && sn > 0) server[0] = 0; return 0; }
#include "jsp_net_pick_flow.h"   // ENHANCEMENT (post-game / pick): the calls of jsp_net_native.cpp, inert here
extern "C" int jsp_pick_pair(jspf::PairOut*) { return 0; }
extern "C" int jsp_pick_active(void) { return 0; }
extern "C" int jsp_pick_pressing(void) { return 0; }
extern "C" int jsp_pick_enabled(void) { return 0; }
extern "C" int jsp_pick_choose(int) { return 0; }
extern "C" int jsp_pick_submit(unsigned, unsigned, int, int) { return 0; }
extern "C" int jsp_net_mesh_players(void) { return 0; }   // ENHANCEMENT (4-player online)
extern "C" uint32_t jsp_net_build_word(void) { return 0; }   // ENHANCEMENT (online menus, room tag 7943): no rollback build word here
extern "C" int jsp_net_native_rollback(void) { return 0; }
extern "C" int jsp_net_ranked_rollback(void) { return 0; }   // ENHANCEMENT (test15, Rank Match labels)
extern "C" int jsp_net_room_kind(unsigned long long) { return 0; }
// ENHANCEMENT (test14, online 1 vs 1): no rollback link in this build, so never 1 vs 1 and no start block
#include "jsp_net_1v1.h"
extern "C" int jsp_online_1v1_applied(void) { return 0; }
extern "C" int jsp_online_1v1_block_start(void) { return 0; }
extern "C" int jsp_online_1v1_block_kind(void) { return 0; }
extern "C" int jsp_online_1v1_role(void) { return 0; }
extern "C" int jsp_online_1v1_gate_live(void) { return 0; }
extern "C" int jsp_online_1v1_room_mode(void) { return 2; }
extern "C" int jsp_online_1v1_fight_mode(void) { return 2; }
#else

#include <atomic>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <random>
#include <array>
#include <cmath>
#include <string>
#include <thread>
#include <vector>
#include <utility>
#include <windows.h>
extern "C" __attribute__((weak)) int jsp_online_menu_overlay_held(void);   // jsp_online_menu.cpp (layout B): its page holds the layer
extern "C" const char* ppu_vfs_root;   // ppu_fs.cpp: the folder holding PS3_GAME (ENHANCEMENT, after-match menu art: jsp_pick_art.h reads its archives)

#include "ps3emu/ps3types.h"
#include "ppu_recomp.h"
#include "jsp_region.h"
#include "jsp_hook_chain.h"
#include "jsp_overlay_api.h"
#include "jsp_net_session.h"
#include "jsp_net_online.h"
#include "jsp_net_badge.h"
#include "jsp_net_delay_rule.h"   // ENHANCEMENT (adaptive input delay, rule 2): the decision, shared with the host simulator
#include "jsp_net_perf.h"   // ENHANCEMENT (match perf summary): input latency, rollback depth, hitches, replay shown; five [perf] lines per match (+ jsp_hitch.h's)
#include "jsp_hitch.h"      // DIAGNOSTIC (per-hitch line): one [perf] hitch line per gap over 50 ms, with where the main thread's time went
#include "jsp_net_ko_rule.h"      // FIX (review of PR 248): the KO / time-up end rules and the live confirmation watermark, shared with net_session_test
#include "jsp_net_repsn_client.h"
#include "jsp_net_glue.h"
#include "jsp_net_report.h"
#include "jsp_net_team_rule.h"    // FIX (review of PR 248): rollback matches are 2 vs 2 only (3 vs 3 refused at the start)
#include "jsp_net_debug_gate.h"   // FIX (review of PR 248): the test switches apply only with JSP_ROLLBACK_ALLOW_DEBUG=1
#include "jsp_stall_rule.h"       // FIX (review of the upstream merge): jsr::stall_cancel_due, the stall's handshake Cancel from the pump thread
extern uint8_t* vm_base;   // the guest address space (DIAGNOSTIC page_dump)
// The per-tick log lines ([net] commit / rollback to tick) cost an unbuffered write each in the hot path: off unless JSP_NET_TICK_LOG=1 (the two-copy test
// compares them, build/bench/iterate.py turns it on). JSP_NET_CLOCK_DIAG=1: count which threads read the guest clock (printed at the end of a match).
static bool tick_log() { static const bool v = [] { const char* e = std::getenv("JSP_NET_TICK_LOG"); return e && e[0] == '1'; }(); return v; }
static bool clock_diag() { static const bool v = [] { const char* e = std::getenv("JSP_NET_CLOCK_DIAG"); return e && e[0] == '1'; }(); return v; }   // ENHANCEMENT (testers): the match report file
#include "jsp_net_m2_link.h"
#include "jsp_session_handshake.h"
#include "jsp_net_match.h"   // ENHANCEMENT (same-link rematch): the match counter's session ids
#include "jsp_net_native_fight.h"   // ENHANCEMENT (native fight takeover): arm / disarm around the rollback session
#include "jsp_net_ranked.h"         // ENHANCEMENT (test14, Ranked Match): room kind, ranked rules, score upload hold
#include "jsp_net_pick_flow.h"      // ENHANCEMENT (post-game / pick, JSP_ROLLBACK_PICK=1): the prompt, the pick round, the pair for the builder (pure, host-tested)
#include "jsp_menu_auto.h"          // ENHANCEMENT (test15 tester request): JSP_MENU_AUTO, the after-match auto presses (default off; pure, host-tested)
#include "jsp_net_pick_drive.h"     // ENHANCEMENT (post-game / pick): the pad gate, the notice-box Cross, the joiner's Ready Cross (pure, host-tested)
#include "jsp_net_pick_own.h"       // FIX (pick7): the planned seats, the predicted fighter map, the match-end rule (pure, host-tested)
#include "jsp_net_menu4.h"          // ENHANCEMENT (test13, JSP_ROLLBACK_PICK_MULTI=1): the menu's players, slots and send peers for 3-4 players; the leave rule (pure, host-tested)
#include "jsp_net_pick_page.h"      // ENHANCEMENT (JSP_PICK_NATIVE_SELECT=1): Select character on the game's own page for every player (pure, host-tested)
#include "jsp_pick_skin.h"         // ENHANCEMENT (after-match menu art): the game's own menu art from the player's archives, and the layouts (pure, host-tested)
extern "C" __attribute__((weak)) void jsp_online_menu_pad_first(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly);   // layout B: its held-button mask
extern "C" __attribute__((weak)) const jpart::Art* jsp_online_menu_after_art(void);   // layout B: its after-match art (one copy)
static_assert(jspf::kTagPostgame == jspnet::kLinkTagPostgame && jspf::kTagPick == jspnet::kLinkTagPick, "one set of link tags");
static_assert((int)jspnet::kLinkTagRanked != (int)jspnet::kLinkTagPostgame && (int)jspnet::kLinkTagRanked != (int)jspnet::kLinkTagPick && jspnet::kLinkTagRanked != 'O' && jspnet::kLinkTagRanked != 'J',
              "the ranked end report has its own first byte (menu 'P' / 'C', 1v1 'O', handshake 'J')");   // FIX (test15 review M5)
#include "jsp_net_four.h"           // ENHANCEMENT (4-player online): pairing, slot claim, mesh factory, leaver rules (pure, host-tested)
#include "jsp_net_seat.h"           // FIX (test17, Ranked 2 vs 2): the rollback slots follow the builder's records, agreed by every PC (pure, host-tested)
#include "jsp_session_reader.h"
#include "jsp_session_manifest.h"
#include "jsp_mods_glue.h"   // rollback_gate, kModsNotAsListed (ENHANCEMENT, mods)
#include "jsp_version_line.h"   // parse_version_txt (ENHANCEMENT, version mismatch message)
#include "jsp_thread_bit.h"   // jtb::thread_bit: guest thread id 1..64 -> mask bit t - 1 (helper-thread register save / restore)
#include "jsp_thread_hold.h"  // jth::Hold: suspend the helper threads around the register save / write-back (FIX test16)
#include "jsp_rb_guard.h"     // FIX (test13): NULL-call loop count, desync-first order, register write-back skips, loader boundary wait (pure, host-tested)
#include "jsp_fs_idle.h"     // FIX (test14): the sound barrier's exact idle test, its causes and the middle-wait switch (pure, host-tested)
#include "jsp_net_1v1.h"      // ENHANCEMENT (test14): online 1 vs 1, the host-decides agreement on the link and its start block (pure, host-tested)

extern "C" {
int jsp_online_repsn_identity(char* server, int sn, char* name, int nn, char* comm, int cn, int* report_rtt);   // jsp_online.cpp: repsn.ini even with enabled=0
int jsp_online_source(void);   // jsp_online.cpp: where the game's own online came from (jpno::OnlineSource)
extern int (*jsp_session_text_hook)(const char* key, char* out, int n);   // jsp_settings.cpp
int jsp_setting_get(const char* key, char* out, int n);
void jsp_setting_changed(void);   // jsp_settings.cpp: bumps jsp_setting_gen so the cached readers re-read
uint64_t jsp_snapshot_ext_pool_evicted(void);
void jsp_snapshot_ext_set_budget_ms(unsigned ms);   // the commit gate's wall-time budget
void jsp_snapshot_ext_budget_reset(void);           // after every session update: one budget from the last update across all gates
void jsp_snapshot_ext_set_idle_hook(void (*fn)());
void jsp_snapshot_ext_set_stop_hook(int (*fn)());   // FIX (test13): the gate gives up at once while this returns nonzero (a guest NULL-call loop)
int jsp_snapshot_ext_parts(uint32_t k, uint64_t* out8);   // DIAGNOSTIC (test13): the 8 hash parts of tick k, for the match report
void jsp_snapshot_ext_guard_summary(void);
void jsp_snapshot_ext_session_end(void);           // FIX (same-link rematch): the next session starts with a full baseline at its tick 1
int jsp_snapshot_ext_rsx_write_hazard(void);      // write guard: the previous capture had RSX commands pending and an RSX-side write into saved memory landed after it
int rsx_d3d12_pipe_effective_state(void);
void jsp_stepper_abort(void);
struct JspTickState { uint32_t done; uint32_t anc_done; uint8_t anc_set, anc_skip; };
void jsp_fight_hash_get_state(JspTickState* s);
void jsp_stepper_net_enable(void* table);
void jsp_stepper_net_disable(void);
int jsp_stepper_local_pad(int port, uint8_t canon[8]);
void jsp_stepper_replay(int on, uint32_t done);
int jsp_snapshot_ext_active(void);
int jsp_snapshot_ext_commit(uint32_t k, ppu_context* c, uint32_t* hash);
uint32_t jsp_snapshot_ext_hash(uint32_t k);
int jsp_snapshot_ext_rollback(uint32_t k, uint32_t to, ppu_context* c);
void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
void jsp_fight_hash_reset_fight(void);   // jsp_fight_hash.cpp (ENHANCEMENT, online rematch): forget the fight that ended, the next one anchors again
void jsp_fight_hash_native_online(int on);   // jsp_fight_hash.cpp (FIX, review of PR 248): 1 = the battle setup table is out of the checksum (native online fight)
int jsp_fight_end_state(void);           // jsp_fight_hash.cpp (ENHANCEMENT, time-up): -1 unknown, 0 running, 1 red, 2 blue, 3 time up (winner not written yet)
int jsp_fight_ko_winner(void);           // jsp_fight_hash.cpp (ENHANCEMENT, online match end): -1 unknown, 0 nobody yet, 1 red won, 2 blue won (guest words: rolled back)
extern volatile int g_ko_track;          // jsp_game.cpp: 1 = find the KO counters even with the default KO count (a rollback match)
extern void (*g_cellpad_filter)(uint32_t port_no, uint16_t* buttons, uint16_t* lx, uint16_t* ly);   // patch 6501 (ENHANCEMENT, post-game / pick: the prompt's pad)
unsigned long long jsp_native_room_seen_ms(void);   // jsp_net_native.cpp (ENHANCEMENT, post-game / pick): when a room-page update last ran (0 = never)
unsigned long long jsp_native_loading_seen_ms(void);   // jsp_net_native.cpp (FIX, mapping run U4): when the online loading scene last ran (0 = never)
unsigned long long jsp_native_page_seen_ms(void);   // jsp_net_native.cpp (ENHANCEMENT, JSP_PICK_NATIVE_SELECT=1): when the Battle settings page last ran (0 = never)
int jsp_native_1v1_on(void);                        // jsp_net_native.cpp (ENHANCEMENT, test14 online 1 vs 1): JSP_ONLINE_1V1 not 0 and the game's own online on
int jsp_native_1v1_built(unsigned* seq);           // jsp_net_native.cpp: the last build's outcome (1 = 1 vs 1) and the build count
unsigned long long jsp_native_1v1_held_ms(void);   // jsp_net_native.cpp: the last Cross the start gate held (0 = none)
unsigned jsp_native_1v1_held_presses(void);        // jsp_net_native.cpp (FIX review M1): the new presses the gate held (monotonic)
uint32_t cellGcm_flip_request_count(void);   // toolkit (FIX pick7, the freeze owner while the after-match menu is up): flips the game requested
void jsp_sound_preload_install(void);        // jsp_sound_preload.cpp (FIX, test8 sound-barrier hitches): the sound archive held in RAM (JSP_SOUND_PRELOAD_MB)
void jsp_sound_preload_fight_start(void);    // jsp_sound_preload.cpp: each session start, how much is still in RAM; the rest read again
// jsp_ghost_rec.cpp (ENHANCEMENT, opt-in: JSP_GHOST_RECORD=1 and JSP_GHOST_RECORD_ONLINE=1, local settings): the ghost recorder of CONFIRMED ticks.
// Read only (guest reads at saves, a writer thread for the files); weak: absent = no online recorder. Off: g_ghost_net stays false, nothing is called.
__attribute__((weak)) int jsp_ghost_net_on(void);
__attribute__((weak)) void jsp_ghost_net_begin(int local_gekko_slot, int players, const char* peer_name);
__attribute__((weak)) void jsp_ghost_net_input(int frame, const uint8_t* wire8, int players);
__attribute__((weak)) void jsp_ghost_net_save(int frame, int fight_seen, int final_frame);
__attribute__((weak)) void jsp_ghost_net_rollback(int frame);
__attribute__((weak)) void jsp_ghost_net_end(void);
}
static bool g_ghost_net = false;   // this session is recorded (jsp_ghost_net_on at its start)

namespace {

// The optional 60 Hz render gate exists only in development builds (JSP_SESSION_RENDER60_PROBE, see jsp_session_startup.cpp); this build has none, so its mode is off.
#if defined(JSP_SESSION_RENDER60_PROBE) && JSP_SESSION_RENDER60_PROBE == 1
extern "C" int jsp_render60_mode(void);
int render60_mode() { return jsp_render60_mode(); }
#else
int render60_mode() { return 0; }
#endif

using namespace jspnet;
constexpr uint32_t kMaxPrediction = 8, kRingDepth = 12;   // ring depth must exceed the prediction window (NetSession::start refuses otherwise)

bool env_on(const char* n) { const char* e = std::getenv(n); return e && *e && e[0] != '0'; }
// FIX (review of PR 248): a test switch of the rollback layer (jpdg::kGated, jsp_net_debug_gate.h) through the gate: its value with JSP_ROLLBACK_ALLOW_DEBUG=1,
// else nothing (the built-in default) and one log line that it was ignored. Every read of a gated key in this file goes through here (net_debug_gate_test.sh).
const char* gated_get(const char* key, char* b, int n)
{
    if (!jsp_setting_get(key, b, n)) b[0] = 0;
    bool ignored = false;
    const char* v = jpdg::honoured(key, b, env_on(jpdg::kAllowKey), &ignored);
    if (ignored) std::fprintf(stderr, "[net] %s=%s ignored: a rollback test switch, honoured only with %s=1 (set on one PC alone it would desync the match)\n", key, b, jpdg::kAllowKey);
    return v;
}
std::vector<std::string> g_own_env;   // names this module set itself: they must not count as debug switches

// ENHANCEMENT (in-game netcode option): ONE place decides the rollback start, before main(), once the online files have been applied (jsp_online.cpp's boot sets PS3_NET_ONLINE).
// The two static constructors (this file's EnvInit and jsp_online_boot, which calls jsp_net_env_part) run in an unspecified order, so each reports in and the last one
// decides (jpno::Rendezvous). The decision (jpno::resolve_env, host-tested) sets the defaults of the snapshot ring, the per-tick fight hash and the turbo stepper
// (what JSP_ROLLBACK=1 always set before) ONLY when it is a valid start; a refused one (the game's own online also on, or not exactly one valid role key) sets none,
// clears JSP_ROLLBACK (sets it to 0) and sets JSP_NET_REFUSED=1; for the pair it also removes PS3_NET_ONLINE so neither runs. Why removing that one variable is enough (toolkit
// libs/network, runtime/ppu/ppu_sysprx.cpp): the game's own online needs PS3_NET_ONLINE in every gate (np_psnr_enabled = PS3_NET_ONLINE and PSNR_SERVER, netctl_online, the host
// socket registration), so PSNR_SERVER and the other keys jsp_online.cpp sets stay inert without it. ASSUMPTION: the runtime reads it lazily (after main()) and nothing in the jsp
// exe sets it later (np_psnr_setup only sets it from a --psnr argument, which the runtime's own boot_main handles, not this exe).
// Remaining: jsp_thread_registry.cpp's TLS callback reads JSP_ROLLBACK at process attach, before any decision, and enables the thread registry (bookkeeping only).
jpno::Rendezvous g_rv;                // constant-initialized (no constructor): safe to use from another translation unit's static constructor
// ENHANCEMENT (display only, default on): why rollback did not start, for the on-screen notice (jsp_net_notice below; jsp_port_menu.cpp draws it on the main menu's top list).
// Plain atomics (constant-initialized): decide_env may run from another translation unit's static constructor, before this file's dynamic initializers.
std::atomic<int> g_refusal{0}, g_refusal_src{0};
void note_off(jpno::Refusal r) { g_refusal_src.store(jsp_online_source()); g_refusal.store(static_cast<int>(r)); }
// ENHANCEMENT (display only, default on): the re-psn rendezvous on the same notice (waiting for the other player, refreshed every 10 s; why the two games
// did not meet). Written by the pump thread (RePsnRendezvous::on_progress, the failure), read by jsp_net_notice; the generation tells the menu to re-read it.
RendezvousNotice g_rdv;
// ENHANCEMENT (lobby): the start decision's lobby outcome (JSP_ROLLBACK=1 with no role key): jsp_net_game_install installs the hooks and opens no session; the
// in-game lobby opens one later (jsp_net_lobby_open). Constant-initialized, like g_refusal (decide_env may run from another translation unit's constructor).
std::atomic<bool> g_boot_lobby{false};
// FIX (log wording, test13 field): the host closes the link because the other player left the native room (native_close); its handshake
// Cancel still carries HostCancelled to any client left, but the host's own log line says why instead of "the host cancelled the match".
// Set by native_poll before native_close, cleared when a link opens (conn_open). Log text only.
std::atomic<bool> g_close_peer_left{false};
void decide_env()
{
    // US only for now (jsp_region.h): the session's frame hooks, the fight tick hash and the snapshot ranges sit at US 1.00 addresses. An EU
    // build refuses a rollback start here, before anything reads the other switches, with the same two variables resolve_env sets on a refusal
    // (JSP_ROLLBACK=0, JSP_NET_REFUSED=1) and nothing else. Unlike resolve_env's both-methods refusal it does NOT remove PS3_NET_ONLINE: on EU
    // rollback never runs, so the game's own online has nothing to clash with and stays as the player set it. It does not call note_off either:
    // the on-screen notice is drawn by the Port Settings module, which is off on EU, so the reason is in the log only (the [net] REFUSED line).
    // A US build never takes this branch: its decision is unchanged.
    if (!jsp_game_is_us() && jpno::flag_on(std::getenv(jpno::kKeyOn))) {
        _putenv_s(jpno::kKeyOn, "0");
        _putenv_s(jpno::kKeyRefused, "1");
        std::fprintf(stderr, "[net] env decision: REFUSED\n[net] REFUSED: rollback netcode is " JSP_NOT_THIS_DISC "\n");
        return;
    }
    std::string why; jpno::Refusal code = jpno::Refusal::None; bool lobby = false;
    const jpno::Boot r = jpno::resolve_env([](const char* k) { return std::getenv(k); },
                                           [](const char* k, const char* v) { _putenv_s(k, v ? v : ""); },   // "" removes the variable on Windows
                                           &g_own_env, &why, &code, &lobby);
    if (r == jpno::Boot::Refused) note_off(code);
    g_boot_lobby.store(r == jpno::Boot::Go && lobby);
    std::fprintf(stderr, "[net] env decision: %s (static constructors arrived: %s first, %s last)\n",
                 r == jpno::Boot::Go ? "rollback start" : r == jpno::Boot::Refused ? "REFUSED" : "rollback not requested",
                 g_rv.order[0] == 1 ? "EnvInit" : "online boot", g_rv.order[1] == 1 ? "EnvInit" : "online boot");
    if (r == jpno::Boot::Refused) std::fprintf(stderr, "[net] REFUSED: %s\n", why.c_str());
    if (g_boot_lobby.load()) std::fprintf(stderr, "[net] rollback lobby: no role key at start; the session is opened at runtime (jsp_net_lobby_open)\n");
}
struct EnvInit { EnvInit() { g_rv.arrive(1, decide_env); } } g_env_init;

// ---- the temporary session layer: what jsp_setting_get answers while a session is installed -----------------------------------------------------------------
std::mutex g_pub_mu;
bool g_pub_active = false;
jpsm::Values g_pub_values;

bool canon_to_text(jpsm::Id id, uint32_t v, char* out, int n)
{
    jpss::Key k;
    if (jpsm::shares_jpss(id, &k)) {
        const auto& r = jpss::kRules[static_cast<size_t>(k)];
        if (v >= r.count) return false;
        std::snprintf(out, (size_t)n, "%s", r.values[v]);
        return true;
    }
    std::snprintf(out, (size_t)n, "%u", v);
    return true;
}
bool text_to_canon(jpsm::Id id, const char* t, uint32_t* out)
{
    jpss::Key k;
    if (jpsm::shares_jpss(id, &k)) {
        const auto& r = jpss::kRules[static_cast<size_t>(k)];
        for (uint8_t i = 0; i < r.count; ++i) if (!std::strcmp(t, r.values[i])) { *out = i; return true; }
        return false;
    }
    char* e = nullptr; const unsigned long v = std::strtoul(t, &e, 10);
    if (e == t || *e) return false;
    *out = (uint32_t)v;
    return true;
}
// Called with the settings mutex held (jsp_settings.cpp): takes only g_pub_mu, never calls back into jsp_setting_*.
int session_text(const char* key, char* out, int n)
{
    jpsm::Id id;
    if (!key || !jpsm::find_id(key, &id) || jpsm::rule(id).boundary == jpsm::Boundary::Startup) return 0;
    std::lock_guard<std::mutex> lk(g_pub_mu);
    if (!g_pub_active) return 0;
    return canon_to_text(id, g_pub_values.v[static_cast<size_t>(id)], out, n) ? 1 : 0;
}

// ---- settings-handshake Reader against the real settings path --------------------------------------------------------------------------------------------------------------
class GameReader : public jpsm::Reader {
public:
    bool startup_value(jpsm::Id id, uint32_t* out) override
    {
        jpss::Key k;
        if (jpsm::shares_jpss(id, &k)) {   // Pipe / Render60: only the actual initialized reader counts, never configuration
            const jpss::ReaderStartup rs = jpss::reader_startup();
            if (!rs.available) return false;
            *out = rs.applied.choices[static_cast<size_t>(k)];
            return true;
        }
        return from_environment(id, out);   // KO target, training cheats, unlock: read once at registration from the environment, so that is their startup value
    }
    bool read_back(jpsm::Id id, uint32_t* out) override
    {
        if (jpsm::rule(id).boundary == jpsm::Boundary::Startup) return startup_value(id, out);
        return from_environment(id, out);   // jsp_setting_get: the session layer (hook) first, else the live value, else the environment
    }
    void applied(const jpsm::Values& v) override { { std::lock_guard<std::mutex> lk(g_pub_mu); g_pub_values = v; g_pub_active = true; } jsp_setting_changed(); }
    // Called only when the layer is removed (the session really ended: end_with calls end_match / match_ended; a mid-match Cancel ends the match, see boundary()).
    void restored() override { { std::lock_guard<std::mutex> lk(g_pub_mu); g_pub_active = false; } jsp_setting_changed(); }
    const char* debug_switch() override
    {
        // WORKAROUND to replace (test tooling only): the two-instance test runs the auto-pilot route and a fixed fight seed, all debug switches by the handshake's list.
        if (env_on("JSP_ROLLBACK_ALLOW_DEBUG")) return nullptr;
        for (const jpsm::DebugSwitch& d : jpsm::kDebugSwitches) {
            bool own = false;
            for (const std::string& s : g_own_env) if (s == d.name) own = true;
            if (own) continue;
            if (jpsm::trigger_hit(d.trigger, std::getenv(d.name), d.arg)) return d.name;
        }
        return nullptr;
    }
private:
    static bool from_environment(jpsm::Id id, uint32_t* out)
    {
        char b[64];
        if (!jsp_setting_get(jpsm::rule(id).name, b, sizeof b) || !b[0]) { *out = jpsm::rule(id).def; return true; }
        return text_to_canon(id, b, out);
    }
};

// ---- state ------------------------------------------------------------------------------------------------------------------------------------------------
enum class Phase { Off, Handshake, Armed, Running, Ended };
struct State {
    bool host = false;
    bool fight_seen = false; uint32_t hud_mark = 0, hud_tick = 0;   // FIX (loading): the fight HUD was drawn since the session started (neutral pad and loading barrier before it)
    uint16_t listen_port = 0; Endpoint join{};
    UdpMux mux; std::unique_ptr<MessageHub> hub; std::unique_ptr<IRendezvous> rz;
    std::unique_ptr<PsnrClientTransport> rp; RePsnRendezvous* rrz = nullptr;   // ENHANCEMENT (rollback over re-psn): the client transport and the rendezvous over it (rz owns the rendezvous)
    std::string path_line; uint64_t path_until = 0;   // the "direct" / "relay" line shown for the first seconds of the match
    std::string left_line;                            // ENHANCEMENT (4-player online): "Player N left", cleared like the path line
    std::unique_ptr<M2LinkT<jpsm::Transport>> link; M2Pump pump;
    GameReader reader; jpsm::EffectiveValues ev{&reader}; jpsm::Caps caps;
    std::unique_ptr<jpsm::Host> mh; std::unique_ptr<jpsm::Client> mc;
    SessionPlan plan; bool plan_ready = false, proposed = false; uint32_t propose_tries = 0;
    std::mutex txt_mu; std::string fail_text;          // fail_text / m2_text: written by the pump thread or main, under txt_mu
    std::atomic<Phase> phase{Phase::Off};
    std::atomic<bool> m2_started{false}, m2_ended{false}, evidence_ready{false};
    std::string m2_text, m2_display; uint32_t base = 0;   // m2_display: what the message line shows instead of m2_text ("" with m2_quiet: the menu notice carries it)
    bool m2_quiet = false;
    NetSession sess; jsx::Stepper stepper; std::unique_ptr<Glue> glue;
    ppu_context* ctx = nullptr; uint32_t done_now = 0;
    uint64_t cancel_since = 0;
    bool skip_sim = false, skip_pad = false, was_replaying = false;
    uint64_t last_run_ms = 0, started_ms = 0, settings_shown_ms = 0;
    std::string shown;
    // ENHANCEMENT (status badge, JSP_ROLLBACK_BADGE=1): main-thread only (boundary, the glue's rollback, end_with). path_word is set once the plan exists.
    bool badge_on = false; std::string badge_shown; jpnb::Values bv; jpnb::Every badge_every, status_every;
    // ENHANCEMENT (ping counter, default on; JSP_ROLLBACK_PING=0 hides it): the round trip under the fight timer (jsp_net_badge.h). Main thread only.
    bool ping_on = true; std::string ping_shown; uint32_t ping_rgba = 0; jpnb::Every ping_every;
    std::atomic<uint64_t> presence_room{0};   // ENHANCEMENT (Discord Join): the re-psn room this game is in (host: the room it created), 0 = none; written by the pump thread
    char presence_srv[160] = {};               // the re-psn server (host:port), set once before the pump thread starts
    std::atomic<int> path_kind{0};   // 0 unknown, 1 direct, 2 relay: written by the pump thread when the rendezvous ends, read by the main thread
    bool record = false;             // ENHANCEMENT (replays, JSP_ROLLBACK_RECORD=1): save the match's recording when it ends (save_replay)
    // ENHANCEMENT (rollback bench, JSP_ROLLBACK_BENCH=N): the fight runs through a local stress session that rolls back N ticks on every tick (no peer, no socket).
    // What it measures, per 10 s window: live ticks per second (30 = the rollback load fits), the wall time of a main-loop iteration that ran a live tick, a re-run tick or
    // no tick, and the snapshot save / restore calls. Main thread only.
    int bench = 0;
    // ENHANCEMENT (replay-driven bench, JSP_ROLLBACK_INPUTS=<replay_dump csv>): player 1's input of every session update comes from a recorded fight instead of the
    // pad, one row per update in order (then a centred, connected pad), so a bench run replays a real human fight with no one at the pad and two runs are comparable.
    std::vector<std::array<uint8_t, 8>> feed; size_t feed_i = 0; bool feed_end_said = false;
    struct Acc { double sum = 0, max = 0; uint64_t n = 0; void add(double v) { sum += v; n++; if (v > max) max = v; } double avg() const { return n ? sum / (double)n : 0; } };
    // ph[k][i]: phase i (1 F.vt[8], 2 F.vt[0xC], 3 pad_update, 4 the scene update) of iterations of kind k (0 live, 1 re-run)
    struct Bench { Acc live, rerun, idle, save, restore; Acc ph[2][5]; uint64_t desyncs = 0; int first_desync = -1; uint64_t win_ms = 0; int64_t last_qpc = 0; int last_kind = -1; } bs, bs_total;
    // ENHANCEMENT (lobby): per-match state that used to be function statics (boundary's HUD-draw watch before the start; reset by reset_match), and the pump
    // thread's per-connection timers and last logged handshake state (pump_tick; reset by conn_close, with the pump thread stopped).
    uint32_t hud_seen = 0; bool hud_seen_set = false;
    uint64_t ev_first = 0, ev_next = 0, wait_next = 0; int hs_last = -2;
    // ENHANCEMENT (online match end): the KO winner of the first CONFIRMED tick that has one (GameGlue commit / hash_only, main thread): 1 red, 2 blue. boundary
    // ends the match on it. ended_ms: when end_with ran; the session object lingers until kLingerMs after it (boundary), then NetSession::stop().
    int match_winner = 0; uint64_t ended_ms = 0;
    // ENHANCEMENT (same-link rematch, jsp_net_match.h): the match counter of the open link (written by the main thread under the pump mutex, read by the pump thread
    // under it), the newest match the other side was seen at (pump thread -> main), the host's beacon timer (pump thread). fresh_gate: a match ended in a fight, so a
    // re-armed match waits until that fight is gone (boundary) before the fight hash may anchor again. last_end_ok: the last end was a normal one (end_with).
    uint32_t match_k = 0; std::atomic<uint32_t> match_jump{0}; uint64_t beacon_next = 0;
    bool fresh_gate = false, last_end_ok = false;
    // FIX (review of the upstream merge): the handshake Cancel for a frame clock stall went to the peer (pump_tick or the boundary, whichever first);
    // cleared by start_session (jsr::stall_cancel_due)
    std::atomic<bool> stall_told{false};
    // ENHANCEMENT (post-game / pick, JSP_ROLLBACK_PICK=1): the prompt and the pick round of the open link (jsp_net_pick_flow.h), under the pump mutex. pick_link:
    // this link was opened for a native room (conn_open; only those get the prompt). pk_*: what the prompt / picker layer draws (main thread, redraw).
    // ENHANCEMENT (after-match menu art): pk is the menu in the game's own look (jsp_pick_skin.h); pk_open_ms starts its fade-in, pk_pic / pk_band_pic
    // cache the painted pictures by their content key (a paint costs ~10 ms; a redraw of the same content only blits).
    jspf::Flow flow; bool pick_link = false;
    // ENHANCEMENT (test13, 3-4 players): the peer ids every menu message goes to (jspm4::menu_seats; 2 players: the one remote, host ? 1 : 0)
    uint8_t menu_to[jspk::kMaxPlayers - 1] = {}; int menu_nto = 0;
    jpskin::View pk;
    std::string pk_key;
    uint64_t pk_open_ms = 0;
    std::string pk_pic_key, pk_band_key, pk_guide_key;
    jpskin::Frame pk_pic, pk_band_pic, pk_guide_pic;
} g;
// FIX (a missed KO): the KO / time-up winner of EVERY saved tick (commit and hash_only, predicted or not), keyed by tick; a re-save after a
// rollback overwrites its entry and a rollback drops the entries after its target. The boundary ends the match on the earliest recorded winner whose tick is
// confirmed (ko_scan). Before, only saves of ticks that were already final were read, so a tick saved while predicted (its prediction right, never saved
// again) hid the KO on one PC: that PC stalled into "Opponent disconnected" while the other ended normally. Main thread; cleared by reset_match.
// FIX (review of PR 248: a predicted result must not survive a disconnect): the rules are in jsp_net_ko_rule.h (host-tested by net_session_test --ko-from);
// g_ko_live is the live confirmation watermark, read at every boundary whose events showed no disconnect (boundary, before ko_scan).
jkr::Ring g_ko;
jkr::Watermark g_ko_live;
void ko_clear() { g_ko.clear(); g_ko_live.reset(); }
// ENHANCEMENT (lobby): an ended match keeps its GekkoNet session this long (its keepalive thread still answers), so the other PC can confirm the last ticks
// (a natural match end has no abort, see end_match_over) before it is destroyed; stopped earlier by a new session or jsp_net_lobby_close.
constexpr uint64_t kLingerMs = 2000;

// ENHANCEMENT (rollback bench): milliseconds from QueryPerformanceCounter (timers only, never simulation).
double qpc_ms(int64_t from, int64_t to) { static LARGE_INTEGER f{}; if (!f.QuadPart) QueryPerformanceFrequency(&f); return (double)(to - from) * 1000.0 / (double)f.QuadPart; }
int64_t qpc_now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
void bench_line(const char* what, const State::Bench& b, double secs)
{
    std::fprintf(stderr, "[bench] %s depth=%d secs=%.1f live_ticks=%llu (%.1f/s) rerun_ticks=%llu | iter ms live avg %.2f max %.2f, rerun avg %.2f max %.2f, idle avg %.2f max %.2f"
                 " | save avg %.2f max %.2f (%llu), restore avg %.2f max %.2f (%llu) | desyncs %llu first %d\n",
                 what, g.bench, secs, (unsigned long long)b.live.n, secs > 0 ? (double)b.live.n / secs : 0.0, (unsigned long long)b.rerun.n, b.live.avg(), b.live.max,
                 b.rerun.avg(), b.rerun.max, b.idle.avg(), b.idle.max, b.save.avg(), b.save.max, (unsigned long long)b.save.n, b.restore.avg(), b.restore.max,
                 (unsigned long long)b.restore.n, (unsigned long long)b.desyncs, b.first_desync);
}
void bench_merge(State::Acc& to, const State::Acc& a) { to.sum += a.sum; to.n += a.n; if (a.max > to.max) to.max = a.max; }
// A phase hook's time, filed by what this iteration runs (bench_iteration sets last_kind at the boundary before the phases run).
void bench_phase(int i, double ms) { if (g.bs.last_kind == 1 || g.bs.last_kind == 2) g.bs.ph[g.bs.last_kind - 1][i].add(ms); }
void bench_phase_line(const State::Bench& b)
{
    const State::Acc (&p)[2][5] = b.ph;
    std::fprintf(stderr, "[bench] phases ms (avg/max): live P1 %.2f/%.2f P2 %.2f/%.2f pad %.2f/%.2f scene %.2f/%.2f | rerun P1 %.2f/%.2f P2 %.2f/%.2f pad %.2f/%.2f scene %.2f/%.2f\n",
                 p[0][1].avg(), p[0][1].max, p[0][2].avg(), p[0][2].max, p[0][3].avg(), p[0][3].max, p[0][4].avg(), p[0][4].max,
                 p[1][1].avg(), p[1][1].max, p[1][2].avg(), p[1][2].max, p[1][3].avg(), p[1][3].max, p[1][4].avg(), p[1][4].max);
}

uint32_t build_id()
{
    const char* e = std::getenv("JSP_NET_BUILD");   // test override
    if (e && *e) return (uint32_t)std::strtoul(e, nullptr, 0);
#ifdef JSP_NET_BUILD_ID
    return (uint32_t)JSP_NET_BUILD_ID;              // from the release content (jsp_build_id.cmake): every PC that builds the same release agrees
#else
    uint32_t h = 2166136261u;                       // built outside the project's CMake (syntax checks): FNV-1a of the compile date and time
    for (const char* p = __DATE__ " " __TIME__; *p; ++p) { h ^= (uint8_t)*p; h *= 16777619u; }
    return h;
#endif
}

// ENHANCEMENT (after-match menu art, JSP_ROLLBACK_PICK=1): the game's own menu art (pause panel, cursor, general dialog, guide strip, button
// glyphs, system font: jsp_pick_art.h), read once from the player's disc copy (<vfs root>/PS3_GAME/USRDIR/data/PS3, the archives the game
// itself reads) on a background thread at the first frame with the switch on, and kept in memory; nothing is written. Until it is there,
// or for any piece it could not read, the layouts draw their fallback shapes (jsp_pick_skin.h). One [pickui] line says what was found.
// Overlay only: no guest memory, pad, watchdog or room-flow state is touched, so the rollback session is unaffected.
std::atomic<const jpart::Art*> g_pk_art{ nullptr };
std::atomic<bool> g_pk_art_started{ false };
void pk_art_start()
{
    if (g_pk_art_started.exchange(true)) return;
    std::string dir = ppu_vfs_root && *ppu_vfs_root ? ppu_vfs_root : ".";
    while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
    dir += "/PS3_GAME/USRDIR/data/PS3";
    std::thread([dir] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const uint64_t t0 = GetTickCount64();
        jpart::DirIo io(dir);
        std::vector<std::string> log;
        // ENHANCEMENT (layout B, JSP_ONLINE_MENU_B=1): the online menus' copy of the same art, when they have read it already (one copy)
        if (const jpart::Art* shared = jsp_online_menu_after_art ? jsp_online_menu_after_art() : nullptr) {
            std::fprintf(stderr, "[pickui] game art: shared with the online menus (%s)\n", shared->summary().c_str());
            g_pk_art.store(shared, std::memory_order_release);
            return;
        }
        // FIX (review S1): a failure here (std::bad_alloc on an odd archive, anything else thrown) must not end the game on this detached
        // thread: g_pk_art stays null, so the layouts keep their fallback shapes, and one [pickui] line says so.
        try {
            const jpart::Art* art = new jpart::Art(jpart::load_art(io, log));   // kept for the process (read by the main thread's redraw)
            for (const std::string& l : log) std::fprintf(stderr, "[pickui] %s\n", l.c_str());
            std::fprintf(stderr, "[pickui] game art: %s (%llu ms)%s\n", art->summary().c_str(), (unsigned long long)(GetTickCount64() - t0),
                         art->any() ? "" : "; the after-match menu draws its fallback shapes");
            g_pk_art.store(art, std::memory_order_release);
        } catch (const std::bad_alloc&) {
            std::fprintf(stderr, "[pickui] game art: out of memory while reading; the after-match menu draws its fallback shapes\n");
        } catch (const std::exception& e) {
            std::fprintf(stderr, "[pickui] game art: not read (%s); the after-match menu draws its fallback shapes\n", e.what());
        } catch (...) {
            std::fprintf(stderr, "[pickui] game art: not read (unknown error); the after-match menu draws its fallback shapes\n");
        }
    }).detach();
}
void pk_blit(const jpskin::Frame& f, float alpha, int lift)
{
    if (f.pic.empty()) return;
    if (alpha >= 1.0f) jsp_overlay_blit_rgba(f.x, f.y + lift, f.pw, f.ph, f.pic.data(), f.pw * 4);
    else {   // the fade-in: the cached picture with its alpha scaled
        static std::vector<uint8_t> tmp;
        tmp = f.pic;
        const unsigned a = (unsigned)(alpha * 256.0f);
        for (size_t i = 3; i < tmp.size(); i += 4) tmp[i] = (uint8_t)((tmp[i] * a) >> 8);
        jsp_overlay_blit_rgba(f.x, f.y + lift, f.pw, f.ph, tmp.data(), f.pw * 4);
    }
    for (const jpskin::TextOp& t : f.text) {
        const uint32_t ta = (uint32_t)((float)(t.rgba >> 24) * alpha);
        jsp_overlay_text_style(t.x, t.y + (float)lift, t.s.c_str(), t.scale, (t.rgba & 0x00FFFFFFu) | ta << 24, t.style);
    }
}
// 0..1 (eased) over the 160 ms after the window opened
float pk_open_t()
{
    const uint64_t now = GetTickCount64();
    const float t = now > g.pk_open_ms ? (float)(now - g.pk_open_ms) / 160.0f : 0.0f;
    return t >= 1.0f ? 1.0f : 1.0f - (1.0f - t) * (1.0f - t);
}
// Paints what changed (before jsp_overlay_begin: the overlay's edit lock stays short); a repeat of the same content reuses the pictures.
void pk_prepare(const jpskin::View& k)
{
    const jpart::Art* art = g_pk_art.load(std::memory_order_acquire);
    const std::string tag = art ? "a" : "f";   // the art arriving repaints
    const jpskin::Painter P(art, [](const std::string& t, float sc) { return jsp_overlay_text_width(t.c_str(), sc); });
    if (k.kind != jpskin::NONE) {
        const std::string key = tag + k.key();
        if (key != g.pk_pic_key) { g.pk_pic_key = key; g.pk_pic = k.kind == jpskin::DIALOG ? jpskin::dialog(P, art, k, 1.0f) : jpskin::menu(P, k, 1.0f, 1.0f); }
    }
    if (!k.guide.empty()) {   // the guide bar where the game's menus have theirs (the foot of the screen)
        std::string key = tag;
        for (const jpskin::Guide& q : k.guide) key += std::to_string(q.glyph) + ',' + std::to_string(q.glyph2) + q.s + '\x1f';
        if (k.room) key += 'R';
        if (key != g.pk_guide_key) { g.pk_guide_key = key; g.pk_guide_pic = jpskin::guide_bar(P, k.guide, k.room); }
    }
    if (!k.band.empty()) {
        const std::string key = tag + (k.room ? "R" : "F") + k.band;
        if (key != g.pk_band_key) { g.pk_band_key = key; g.pk_band_pic = jpskin::band(P, art, k.band, k.room); }
    }
}
// The game's own string `id` (its message tables: PAU_011 "Fight again", BUT_000 "Confirm", ...) once the art is read, else `dflt`.
std::string pk_word(const char* id, const char* dflt)
{
    const jpart::Art* a = g_pk_art.load(std::memory_order_acquire);
    return a ? a->word(id, dflt) : std::string(dflt);
}
void pk_draw(const jpskin::View& k)
{
    if (k.kind != jpskin::NONE) { const float open = pk_open_t(); pk_blit(g.pk_pic, open, (int)((1.0f - open) * 12.0f)); if (!k.guide.empty()) pk_blit(g.pk_guide_pic, open, 0); }
    if (!k.band.empty()) pk_blit(g.pk_band_pic, 1.0f, 0);
}

// The glue's overlay layer holds the message line (bottom left), when on the status badge (top left) and the ping counter (under the fight timer, bottom right);
// a change of any redraws all.
// The layer is shared: the Training readout (jsp_game.cpp) yields while this glue holds it (jsp_net_overlay_held, read from the game's pad thread).
std::atomic<bool> g_layer_held{false};
std::atomic<bool> g_menu_yield{false};   // FIX (layout B review): a redraw skipped while the online menus held the layer (native_poll draws it after)
void redraw()
{
    if (jsp_online_menu_overlay_held && jsp_online_menu_overlay_held()) { g_menu_yield = true; return; }   // their page covers the screen
    const std::string& s = g.shown; const std::string& b = g.badge_shown; const std::string& p = g.ping_shown;
    const jpskin::View& k = g.pk;
    if (s.empty() && b.empty() && p.empty() && k.kind == jpskin::NONE && k.band.empty()) { g_layer_held = false; jsp_overlay_close(); return; }
    g_layer_held = true;   // before begin(): the readout must not start a drawing over this one
    const bool menu = k.kind != jpskin::NONE || !k.band.empty();
    if (menu) pk_prepare(k);   // ENHANCEMENT (post-game / pick): the menu in the game's own look
    if (!jsp_overlay_begin(1280, 720)) { g_layer_held = false; return; }
    if (menu) pk_draw(k);
    if (!b.empty()) {
        const float bw = jsp_overlay_text_width(b.c_str(), jpnb::kScale);
        jsp_overlay_fill_rect(jpnb::kBoxX, jpnb::kBoxY, (int)(bw > 0 ? bw : 360) + 2 * jpnb::kBoxPad, jpnb::kBoxH, JSP_RGBA(0, 0, 0, 160));
        jsp_overlay_text_style(jpnb::kX, jpnb::kY, b.c_str(), jpnb::kScale, JSP_RGBA(255, 255, 255, 255), 0);
    }
    if (!p.empty()) {
        const float pw = jsp_overlay_text_width(p.c_str(), jpnb::kPingScale);
        jsp_overlay_fill_rect(jpnb::ping_box_x(p, pw), jpnb::kPingBoxY, jpnb::ping_box_w(p, pw), jpnb::kPingBoxH, JSP_RGBA(0, 0, 0, 160));
        jsp_overlay_text_style(jpnb::ping_x(p, pw), jpnb::kPingY, p.c_str(), jpnb::kPingScale, g.ping_rgba, 0);
    }
    if (!s.empty()) {
        const float w1 = jsp_overlay_text_width(s.c_str(), 1.0f), sc = w1 > 1180 ? 1180 / w1 : 1.0f, w = w1 * sc;   // a long line (the version mismatch) shrinks to fit the width
        jsp_overlay_fill_rect(30, 640, (int)(w > 0 ? w : 800) + 40, 50, JSP_RGBA(0, 0, 0, 190));
        jsp_overlay_text_style(50, 652 + 10.5f * (1 - sc), s.c_str(), sc, JSP_RGBA(255, 255, 255, 255), 0);
    }
    jsp_overlay_end();
}
void show(const std::string& s) { if (s == g.shown) return; g.shown = s; redraw(); }
void badge(const std::string& b) { if (b == g.badge_shown) return; g.badge_shown = b; redraw(); }
void ping_hide() { if (g.ping_shown.empty()) return; g.ping_shown.clear(); redraw(); }
std::string path_word() { const int k = g.path_kind.load(); return k == 1 ? "direct" : k == 2 ? "relay" : ""; }
// ENHANCEMENT (input lag, smoothness audit cause 2): ON by default since 2026-11-21 (JSP_INPUT_DELAY_AUTO=0 turns it off). On a good link (ping <= ~40 ms with little jitter) it settles on 1 tick (the start value is the
// manifest's InputDelay, default 3 since test10: every real link in the bundles went 2 -> 3 at its first reading), and it only goes higher when the trip needs it. The peers need not agree on it: GekkoNet stamps each input with its
// frame, both PCs simulate the same stamped inputs, and a delay change only moves which frame a local input lands on (sync.cpp SetDelay: a longer delay
// repeats the last input to fill the gap; a shorter one drops local inputs until the clock catches up). So the determinism rule is not touched.
// ENHANCEMENT (adaptive input delay). Every 2 s this peer sets its OWN input delay from the measured round trip: the delay that covers the one-way trip plus
// the jitter, so the other peer's inputs arrive before they are needed and a rollback (whose re-run costs more than a frame in this port today) stays rare.
// The decision is jsp_net_delay_rule.h (pure, so net_four_sim runs the same code): rule 2 by default (since 2026-11-21, tester support bundle 1: the match
// ran at 2 ticks while it needed 3, the averaged jitter hid the spikes, and 5-8 tick rollbacks went unanswered): a percentile of GekkoNet's single round
// trips over the last 8 s instead of its average and an EMA of its jitter, a first reading 4 s after the sync (raising at most one tick before 10 s: the
// fight-start stall), a larger margin from 80 ms, one tick up at once after two rollbacks deeper than 2 ticks within 10 s, and down one tick at a time
// after 10 calm seconds. JSP_INPUT_DELAY_RULE=1 is the earlier rule
// (EMA, first reading at 10 s, two readings to raise). Switches: JSP_INPUT_DELAY_AUTO (0 = off), _MIN, _MAX, _MARGIN_MS, and for rule 2 _FIRST_MS, _PCT,
// _SAMPLES, _HIGH_PING_MS, _HIGH_MARGIN_MS, _UP_VOTES, _DOWN_VOTES, _DEEP_TICKS, _DEEP_COUNT (0 = no depth trigger), _DEEP_WINDOW_MS, _HOLD_MS
// (all JSP_INPUT_DELAY_AUTO_*; see the header for each). Read once per process.
// Each peer changes only its own delay: inputs are stamped with their tick, so the two peers need not agree (the manifest's InputDelay is the start value).
// FIX (rematch inherited delay state): the rule's state is per match (reset_match).
// ENHANCEMENT (rematch carry, JSP_INPUT_DELAY_AUTO_CARRY=0 turns it off): what the rule's state of a match says it settled on (jpdr::settled, >= 20 s) is kept
// at end_with with a key of the link and its peer (link_key), and the next session on the SAME link starts there instead of the manifest's value
// (start_session); conn_open and conn_close clear it, so it never crosses a link, a room or a peer. Per peer like every delay change: only which frame this
// PC's own inputs land on moves.
// ENHANCEMENT (slow-link start, host simulation net_four_sim): rule 2 starts at 3 ticks, before its first reading at 4 s, when the round trips seen from the sync are
// all 100 ms or more, measured (JSP_INPUT_DELAY_AUTO_SLOW_START=0 turns it off; _SLOW_START_MS, _SLOW_START_DELAY, _SLOW_START_SAMPLES). Each PC decides for its own
// delay, as above; see jsp_net_delay_rule.h.
// ENHANCEMENT (worst remote, 2v2): the rule reads the worst remote slot's round trips (SessionStats::worst_*), not the first remote's: with 4 PCs a far third
// PC was never seen. With one remote PC nothing changes.
// FIX (fight-start stall, runs native-rb1/rb2: the first reading of a match said ping 243-416 ms on a 60 ms link and jumped the delay to 4): see the guard above.
// FIX (ping includes the answer wait): GekkoNet answers a ping at its next poll, once a tick, so the measured round trip carries up to one tick (33 ms) of
// waiting that is no network time (rb1: 30 ms each way measured 94-100 ms); the rule takes up to half the round trip, capped at one tick, off before halving.
// FIX (delay flapping, two-copy run native-rb1: 2 -> 3 -> 2 every 6-10 s on a steady 30 ms link): lowering needs five calm readings (10 s) in both rules.
// ENHANCEMENT (post-game / pick): JSP_ROLLBACK_PICK=1 (jspf::key_on), read once; default 0 = no prompt, no pick, no roster write (today's behaviour).
bool pick_on() { static int v = -1; if (v < 0) { char b[8] = {}; v = jsp_setting_get(jspf::kKey, b, sizeof b) && jspf::key_on(b) ? 1 : 0; } return v == 1; }
// ENHANCEMENT (test13): JSP_ROLLBACK_PICK_MULTI=1 (jspm4::key_on) opens the menu on links of 3-4 players too; default 0 = 2 players only (test12's behaviour)
bool pick_multi_on() { static int v = -1; if (v < 0) { char b[8] = {}; v = jsp_setting_get(jspm4::kKey, b, sizeof b) && jspm4::key_on(b) ? 1 : 0; } return v == 1; }
// FIX (test11 field, room 77): JSP_PICK_QUIT_TELL (default 1): a window closed at the after-match menu tells the other PCs at once (jsp_net_quitting); 0 = as before
bool pick_quit_tell_on() { static int v = -1; if (v < 0) { char b[8] = {}; v = jsp_setting_get("JSP_PICK_QUIT_TELL", b, sizeof b) && b[0] == '0' && !b[1] ? 0 : 1; } return v == 1; }
std::atomic<int> g_pick_active{0};   // jsp_pick_active(): a pair is applied at the coming build (read on guest threads; written by pick_frame)
// ENHANCEMENT (test14, online 1 vs 1; jsp_net_1v1.h): JSP_ONLINE_1V1 (this PC's switch, default on) and JSP_ONLINE_MODE (the host's offer, default 2v2),
// both read once per link when it is planned. g_one (pump mutex): the agreement of the open link; g_one_link: the link is a 2-player Friendly Match
// native-room link (the only fights the builder hooks change; a room seen as Ranked is left out). Lock-free mirrors for the game and guest threads
// (FIX review 2, 4: refreshed under the pump mutex right after every change, not one pump tick later): g_one_mode / g_one_until (the mode this PC
// would build now and when a 1 vs 1 of it ends by itself), g_one_block (the link's own start block), g_one_cool (the cooldown deadline),
// g_one_plan_block (FIX review 1c: a host that will offer 1 vs 1 while its link is still being planned), g_one_role (the last link's role),
// g_one_offer_now (the open link's fixed offer for the room tag, -1 = none). g_one_giveup_room (main thread): the native room where the host's
// start waited kGiveUpMs; its next links offer 2 vs 2.
bool one_on() { return jsp_native_1v1_on() != 0; }   // jsp_net_native.cpp: read once at start, the same switch its builder hooks and start gate use
jsp1::Mode one_offer() { if (!one_on()) return jsp1::TWO; char m[16] = {}; jsp_setting_get(jsp1::kModeKey, m, sizeof m); return jsp1::mode_from(m); }
jsp1::ModeLink g_one;
bool g_one_link = false;
int g_one_said = -1;   // the last logged applied mode of the link (pump thread)
unsigned g_one_seq = 0;   // the native build count this link last reported (pump thread)
jsp1::Mode g_one_link_offer = jsp1::TWO;
std::atomic<int> g_one_block{0}, g_one_mode{0}, g_one_plan_block{0}, g_one_role{0}, g_one_offer_now{-1};
std::atomic<unsigned long long> g_one_cool{0}, g_one_until{0};
uint64_t g_one_giveup_room = 0;
// FIX (test14 field): g_one_in_room = this PC is in a native room (native_poll; the gate holds only there); g_one_pre_block = the host's start waits
// before its 1 vs 1 link is planned (jsp1::pre_block, native_poll), g_one_pre_room its room (for the give-up)
std::atomic<int> g_one_in_room{0}, g_one_pre_block{0};
uint64_t g_one_pre_room = 0;
// Pump mutex held (or the pump thread stopped): the mirrors from g_one now.
void one_mirror(uint64_t t)
{
    g_one_mode = (int)g_one.applied(t);
    g_one_until = g_one.applied_until(t);
    g_one_block = g_one.link_block(t) ? 1 : 0;
    g_one_cool = g_one.cool_until();
}
// ENHANCEMENT (4-player online, JSP_ROLLBACK_MAX_PLAYERS = 2..4, default 2 = two players only): with 3-4 peers in the plan the input delay and the ping counter
// follow the WORST link (this PC's inputs must reach every other PC in time; with 2 peers that is the one remote, as before): the rule reads the worst
// connected remote's average, jitter, last round trip and count together (SessionStats::worst_*, jpdr::worst_of: the largest average + 2 x jitter), with
// its JSP_INPUT_DELAY_AUTO_MULTI_MIN / _MAX range (default 2..5 ticks: from the 4-player simulator, not measured) and, when set, JSP_INPUT_DELAY_AUTO_MULTI_MARGIN_MS
// for both margins; every other parameter (the slow-link start, the depth trigger) is rule 2's own, so with 3-4 peers a slow link starts at
// min(SLOW_START_DELAY, MULTI_MAX) = 3 and the rule moves within 2..5 from there. The time-sync stretch may reach 4 ms a tick, and one leaver does not
// end the match (see the Disconnected event). With 2 peers nothing changes.
int max_players()
{
    static int m = 0;
    if (!m) { char b[8] = {}; m = jsp4::max_players(jsp_setting_get("JSP_ROLLBACK_MAX_PLAYERS", b, sizeof b) ? b : nullptr); }
    return m;
}
bool multi_peer() { return max_players() > 2 && g.plan.remotes.size() > 1; }
void g_nat_replan_next(bool count = false);   // ENHANCEMENT (4-player online): after a slot-mismatch (or, count = true, a player-count) refusal (defined with g_nat)
int test_bots();            // ENHANCEMENT (4-player online): TEST ONLY extra peers (defined with g_nat)
jpdr::Params g_ad_pm;      // ENHANCEMENT (4-player online): the rule's parameters with 3-4 peers (adapt_settings)
jpdr::State g_ad;   // per match (reset_match)
int g_ad_on = -1;   // the switches are read once per process
jpdr::Params g_ad_p;
jpdr::Carry g_ad_carry;      // ENHANCEMENT (rematch carry): per link (conn_open / conn_close clear it)
int g_ad_carry_on = 1;       // JSP_INPUT_DELAY_AUTO_CARRY (0 = off)
// FIX (depth trigger vs a slow peer): the time sync's largest stretch of this PC's ticks in about the last second (us; boundary), for jpdr::Reading. Per match.
uint32_t g_ts_peak_us = 0; uint64_t g_ts_peak_ms = 0;
int g_ad_man_delay = -1;     // ENHANCEMENT (rematch carry): the manifest's InputDelay of the running match (start_session), kept with the carry
// The link and its peer, for the carry: the plan's session id (the host's random id of this link), every remote endpoint and the re-psn room. 0 = no plan.
uint64_t link_key()
{
    if (!g.plan_ready || !g.plan.session_id || g.plan.remotes.empty()) return 0;
    uint64_t h = 1469598103934665603ull;
    auto mix = [&h](const void* p, size_t n) { const uint8_t* b = (const uint8_t*)p; for (size_t i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; } };
    const uint64_t sid = g.plan.session_id, room = g.presence_room.load();
    mix(&sid, sizeof sid); mix(&room, sizeof room); mix(&g.plan.total_players, 1); mix(&g.plan.local_first, 1);
    for (const PeerSlots& r : g.plan.remotes) { const std::string e = to_string(r.ep); mix(e.data(), e.size()); mix(&r.first_slot, 1); }
    return h ? h : 1;
}
// ENHANCEMENT (rollback hitches, JSP_ROLLBACK_PREDICTION=N, 1..8, default 6; 8 = as before): how many ticks this PC may run ahead on predicted inputs before
// it waits (GekkoNet's input prediction window, set at the first synced boundary of each match; the session is created with 8). It caps the deepest
// rollback, and so the longest hitch, at N ticks (testers: 8-tick rollbacks). Each PC alone: it only changes when this PC waits, never which inputs a tick
// simulates. Host simulation (PR #248, Update 3): 6 is neutral to slightly better than 8 on 99-129 ms links; 4 or lower is worse (waits replace hitches).
int g_ad_pred = 6;
int g_ts_gain_us = 5000, g_ts_max_us = 25000;   // FIX (time sync can't follow a slow PC): JSP_TIMESYNC_GAIN_US / _MAX_US (jsp_net_delay_rule.h)
int g_test_slow_ms = 0;                         // TEST: JSP_TEST_SLOW_MS, ms slept at every session update (a slow PC in two-copy runs)
void adapt_settings()
{
    if (g_ad_on >= 0) return;
    char b[16] = {};
    g_ad_on = !(jsp_setting_get("JSP_INPUT_DELAY_AUTO", b, sizeof b) && b[0] == '0');   // default on (see above)
    auto num = [&b](const char* key, int& v) { b[0] = 0; if (jsp_setting_get(key, b, sizeof b) && b[0]) v = std::atoi(b); };
    jpdr::Params& p = g_ad_p;
    num("JSP_INPUT_DELAY_RULE", p.rule);
    num("JSP_INPUT_DELAY_AUTO_MIN", p.lo); num("JSP_INPUT_DELAY_AUTO_MAX", p.hi); num("JSP_INPUT_DELAY_AUTO_MARGIN_MS", p.margin_ms);
    num("JSP_INPUT_DELAY_AUTO_FIRST_MS", p.first_ms); num("JSP_INPUT_DELAY_AUTO_PCT", p.pct); num("JSP_INPUT_DELAY_AUTO_SAMPLES", p.samples);
    num("JSP_INPUT_DELAY_AUTO_HIGH_PING_MS", p.high_ping_ms); num("JSP_INPUT_DELAY_AUTO_HIGH_MARGIN_MS", p.high_margin_ms);
    num("JSP_INPUT_DELAY_AUTO_UP_VOTES", p.up_votes); num("JSP_INPUT_DELAY_AUTO_DOWN_VOTES", p.down_votes);
    num("JSP_INPUT_DELAY_AUTO_DEEP_TICKS", p.deep_ticks); num("JSP_INPUT_DELAY_AUTO_DEEP_COUNT", p.deep_count);
    num("JSP_INPUT_DELAY_AUTO_DEEP_WINDOW_MS", p.deep_window_ms); num("JSP_INPUT_DELAY_AUTO_HOLD_MS", p.hold_ms);
    num("JSP_INPUT_DELAY_AUTO_DEADBAND_MS", p.deadband_ms); num("JSP_INPUT_DELAY_AUTO_DEEP_STRETCH_US", p.deep_stretch_us);
    num("JSP_INPUT_DELAY_AUTO_CARRY", g_ad_carry_on);
    // ENHANCEMENT (slow-link start, jsp_net_delay_rule.h): see below for its default in this build
    num("JSP_INPUT_DELAY_AUTO_SLOW_START_MS", p.slow_ms); num("JSP_INPUT_DELAY_AUTO_SLOW_START_DELAY", p.slow_delay);
    num("JSP_INPUT_DELAY_AUTO_SLOW_START_SAMPLES", p.slow_samples);
    // test11 (4-player merge): OFF by default here. test10 starts every match at 3 (JSP_INPUT_DELAY's default, 9c628fe), so this start only differed when a
    // match starts lower (a host's JSP_INPUT_DELAY=2, or the rematch carry settled at 2), and keeping it off keeps 2-player play as test10 had it.
    // JSP_INPUT_DELAY_AUTO_SLOW_START=1 turns it on (=0 off, as before).
    { b[0] = 0; const bool set = jsp_setting_get("JSP_INPUT_DELAY_AUTO_SLOW_START", b, sizeof b) && b[0]; if (!set || b[0] == '0') p.slow_ms = 0; }
    num("JSP_ROLLBACK_PREDICTION", g_ad_pred);
    num("JSP_TIMESYNC_GAIN_US", g_ts_gain_us); num("JSP_TIMESYNC_MAX_US", g_ts_max_us); num("JSP_TEST_SLOW_MS", g_test_slow_ms);
    g_ts_gain_us = std::min(std::max(g_ts_gain_us, 0), 20000); g_ts_max_us = std::min(std::max(g_ts_max_us, 0), 50000); g_test_slow_ms = std::min(std::max(g_test_slow_ms, 0), 100);
    std::fprintf(stderr, "[net] time sync: up to %d us longer per tick, %d us per frame ahead beyond 1.5 (JSP_TIMESYNC_GAIN_US / _MAX_US)%s\n", g_ts_max_us, g_ts_gain_us,
                 g_test_slow_ms ? " -- TEST: JSP_TEST_SLOW_MS is set, this copy sleeps at every tick" : "");
    g_ad_pred = std::min(std::max(g_ad_pred, 1), 8);
    if (g_ad_pred != 8) std::fprintf(stderr, "[net] prediction window %d ticks (JSP_ROLLBACK_PREDICTION; 8 = as before)\n", g_ad_pred);
    p.clamp();
    g_ad_pm = p; g_ad_pm.lo = 2; g_ad_pm.hi = 5;   // ENHANCEMENT (4-player online): see max_players()
    num("JSP_INPUT_DELAY_AUTO_MULTI_MIN", g_ad_pm.lo); num("JSP_INPUT_DELAY_AUTO_MULTI_MAX", g_ad_pm.hi);
    { int mm = -1; num("JSP_INPUT_DELAY_AUTO_MULTI_MARGIN_MS", mm); if (mm >= 0) { g_ad_pm.margin_ms = mm; g_ad_pm.high_margin_ms = mm; } }
    g_ad_pm.clamp();
    if (!g_ad_on) std::fprintf(stderr, "[net] adaptive input delay off (JSP_INPUT_DELAY_AUTO=0: the manifest's InputDelay holds)\n");
    else if (p.rule == 1) std::fprintf(stderr, "[net] adaptive input delay on (%d..%d ticks, margin %d ms; JSP_INPUT_DELAY_AUTO=0 turns it off)\n", p.lo, p.hi, p.margin_ms);
    else std::fprintf(stderr, "[net] adaptive input delay on (%d..%d ticks, margin %d ms; rule 2: p%d of %d round trips, margin %d ms from %d ms, first reading %d ms, "
                      "depth trigger %d rollbacks > %d ticks in %d ms, not while stretching > %d us; deadband %d ms; rematch carry %s; JSP_INPUT_DELAY_AUTO=0 turns it off)\n",
                      p.lo, p.hi, p.margin_ms, p.pct, p.samples, p.high_margin_ms, p.high_ping_ms, p.first_ms, p.deep_count, p.deep_ticks, p.deep_window_ms,
                      p.deep_stretch_us, p.deadband_ms, g_ad_carry_on ? "on" : "off");
    if (g_ad_on && p.rule == 2) {
        if (p.slow_ms > 0) std::fprintf(stderr, "[net] slow-link start on: %d ticks from the sync when the round trip is %d ms or more (JSP_INPUT_DELAY_AUTO_SLOW_START=0 turns it off)\n",
                                        std::min(p.slow_delay, p.hi), p.slow_ms);
        else std::fprintf(stderr, "[net] slow-link start off (the default; JSP_INPUT_DELAY_AUTO_SLOW_START=1 turns it on)\n");
    }
    if (g_ad_on && max_players() > 2)   // ENHANCEMENT (4-player online): the range with 3-4 peers (multi_peer)
        std::fprintf(stderr, "[net] with 3-4 players: input delay %d..%d ticks, margin %d ms (JSP_INPUT_DELAY_AUTO_MULTI_MIN, _MAX, _MARGIN_MS)%s\n", g_ad_pm.lo, g_ad_pm.hi,
                     g_ad_pm.margin_ms, g_ad_pm.rule == 2 && g_ad_pm.slow_ms > 0 ? "; a slow-link start goes to min(SLOW_START_DELAY, max)" : "");
}
// A rollback of `depth` ticks (the glue's rollback, main thread): rule 2's depth trigger.
void adapt_note_rollback(int64_t depth) { if (g_ad_on > 0 && !g.bench) jpdr::note_rollback(g_ad, multi_peer() ? g_ad_pm : g_ad_p, GetTickCount64(), depth); }
void adapt_delay(uint64_t now)
{
    adapt_settings();
    if (!g.sess.synced()) return;
    if (!g_ad.start && g_ad_pred != 8) g.sess.set_prediction_window((uint8_t)g_ad_pred);   // once per match (g_ad is reset per match)
    if (!g_ad_on) { if (!g_ad.start) g_ad.start = now; return; }
    jpdr::note_time(g_ad, now, g.bv.delay);   // ENHANCEMENT (rematch carry): the time at each delay, for jpdr::settled at the match end
    const jpdr::Params& prm = multi_peer() ? g_ad_pm : g_ad_p;   // ENHANCEMENT (4-player online)
    const jpdr::Decision d = jpdr::step(g_ad, prm, now, [] {
        const SessionStats st = g.sess.stats();
        // ENHANCEMENT (worst remote, 2v2; 4-player online): the worst connected remote slot's numbers (one remote PC: the same as ping_ms .. rtt_seq;
        // see jsp_net_delay_rule.h and NetSession::stats)
        jpdr::Reading r; r.ping_avg = st.worst_ping_ms; r.jitter = st.worst_jitter_ms; r.last_ping = st.worst_last_ping_ms; r.rtt_seq = st.worst_rtt_seq;
        r.cur = st.local_delay;
        r.stretch_us = jpdr::stretch_recent(g_ts_peak_us, g_ts_peak_ms, GetTickCount64());   // FIX (depth trigger vs a slow peer): 0 when over ~1 s old
        return r;
    });
    if (std::strcmp(d.why, "slow peer") == 0 && (g_ad.deep_skips == 1 || g_ad.deep_skips % 20 == 0))   // FIX (depth trigger vs a slow peer): the first skip of a match, then every 20th
        std::fprintf(stderr, "[net] input delay %d kept: %d rollbacks deeper than %d ticks, but this PC stretches its ticks %u us for a slower peer (%u skipped this match)\n",
                     d.cur, g_ad_p.deep_count, g_ad_p.deep_ticks, g_ad.stretch_us, g_ad.deep_skips);
    if (d.want < 0 || d.want == d.cur) return;
    g.sess.set_local_delay((uint8_t)d.want); g.bv.delay = d.want;
    // The line starts as before ("input delay A -> B ticks (ping P ms, jitter J ms"): GekkoNet's averages, whatever the rule.
    if (g_ad_p.rule == 1) std::fprintf(stderr, "[net] input delay %d -> %d ticks (ping %.1f ms, jitter %.1f ms)\n", d.cur, d.want, d.ping_avg, d.jitter_avg);
    else if (std::strcmp(d.why, "slow link") == 0) std::fprintf(stderr, "[net] input delay %d -> %d ticks (ping %.1f ms, jitter %.1f ms; slow-link start: round trip %.1f ms >= %d ms)\n",
                                           d.cur, d.want, d.ping_avg, d.jitter_avg, d.ping, g_ad_p.slow_ms);
    else if (d.why[0] == 'r') std::fprintf(stderr, "[net] input delay %d -> %d ticks (ping %.1f ms, jitter %.1f ms; %d rollbacks deeper than %d ticks within %d ms)\n",
                                           d.cur, d.want, d.ping_avg, d.jitter_avg, g_ad_p.deep_count, g_ad_p.deep_ticks, g_ad_p.deep_window_ms);
    else std::fprintf(stderr, "[net] input delay %d -> %d ticks (ping %.1f ms, jitter %.1f ms; round trip median %.1f ms, p%d +%.1f ms, need %.1f ms)\n",
                      d.cur, d.want, d.ping_avg, d.jitter_avg, d.ping, g_ad_p.pct, d.jitter, d.need_ms);
}
void log_status() { g.bv.path = path_word(); std::fprintf(stderr, "[net] %s\n", jpnb::log_line(g.bv).c_str()); }
// ENHANCEMENT (match perf summary, jsp_net_perf.h): per match (reset_match), main thread; from the first fight HUD draw, never in the bench.
jpperf::Match g_perf; int64_t g_perf_t0 = 0;
// DIAGNOSTIC (per-hitch line, jsp_hitch.h; always on with the perf summary): per match (reset_match), main thread. g_hz_exit = QPC when the last armed
// boundary ended (0 = none yet), g_hz_after_rerun = that boundary granted a re-run tick (the guest stretch after it is replay time).
jph::Match g_hz; int64_t g_hz_exit = 0; bool g_hz_after_rerun = false;
extern "C" int jsp_hitch_diag_on(void);   // jsp_stepper.cpp: JSP_HITCH_DIAG (default 1); 0 = no stage timing, no lines
bool hitch_on() { static const bool v = jsp_hitch_diag_on() != 0; return v; }
double perf_now() { if (!g_perf_t0) g_perf_t0 = qpc_now(); return qpc_ms(g_perf_t0, qpc_now()); }
bool perf_on() { return !g.bench && g.fight_seen; }
void perf_log()
{
    if (g.bench || !g.started_ms) return;
    const std::string s = jpperf::lines(g_perf, path_word().c_str(), g.rrz ? "re-psn" : "direct IP", g.host ? "host" : "join", g.match_k,
                                        (double)(GetTickCount64() - g.started_ms) / 1000.0);
    std::fputs(s.c_str(), stderr);
    if (hitch_on()) std::fputs(jph::summary(g_hz).c_str(), stderr);   // DIAGNOSTIC (per-hitch line): the hitches per cause
}

uint64_t rz_rejected() { if (auto* d = dynamic_cast<DirectRendezvous*>(g.rz.get())) return d->rejected_hello; return g.rrz ? g.rrz->rejected_members : 0; }
// FIX (rollback determinism, JSP_AUDIO_TICKLOCK=0 turns it off, only with JSP_ROLLBACK_ALLOW_DEBUG=1): tick-locked audio (patch 3005). The game's sound library advances on the audio device's
// clock, and the game acts on it (a voice line that ends starts the next sound; the pre-fight intro camera waits for one): two PCs did that on ticks 1-4 apart
// (two-copy tests: the playback count at 0x0094DEC4 at ticks 969-1031, then the intro camera at tick 1068). In a match the audio advances 6.25 blocks
// (1/30 s) per tick, and the next tick waits until the game's audio thread took them; a rollback moves the audio back with the tick, re-runs are muted.
extern "C" volatile long long g_ps3_audio_lock_target, g_ps3_audio_lock_done;
extern "C" volatile int g_ps3_audio_lock_mute;
// FIX (choppy fight audio, patch 3008): the time-sync stretch of the tick period that starts at this boundary, in microseconds (0 = none). The output
// side of the lock plays the tick's blocks over the stretched period (AUDIO_LOCK_FF=0 turns that off); written before ps3_audio_lock_set_target, whose
// release store publishes it. Output only: the blocks mixed, the read index and the notify events do not depend on it.
extern "C" volatile int g_ps3_audio_lock_stretch_us;
extern "C" volatile long long g_ps3_audio_lock_tick_end;   // toolkit patch 3014: where this boundary's tick ends (-1 = every idle ends a tick); output side only
extern "C" int ps3_audio_lock_idle(void);
extern "C" void ps3_audio_lock_rewind(long long blocks);
extern "C" void ps3_audio_lock_set_target(long long blocks);   // sets the target and wakes the mix thread
bool audio_lock_on() { static const bool v = [] { char b[8] = {}; const char* g = gated_get("JSP_AUDIO_TICKLOCK", b, sizeof b); return !(g && g[0] == '0'); }(); return v; }
long long audio_blocks_at(uint32_t done) { return (long long)(done - g.base) * 25 / 4; }   // 48000 / 256 / 30 = 6.25 blocks per tick
uint64_t g_audio_waits = 0, g_audio_timeouts = 0; double g_audio_wait_ms = 0;
void audio_lock_wait()
{
    const int64_t t0 = qpc_now();
    for (int spins = 0; !ps3_audio_lock_idle(); spins++) {
        if (qpc_ms(t0, qpc_now()) > 250.0) { if (g_audio_timeouts++ < 5) std::fprintf(stderr, "[net] audio lock: the audio thread did not take its blocks within 250 ms (target %lld, mixed %lld)\n", (long long)g_ps3_audio_lock_target, (long long)g_ps3_audio_lock_done); break; }
        if (spins > 50) { Sleep(0); if ((spins & 63) == 0) g.sess.poll(); }
    }
    g_audio_waits++; g_audio_wait_ms += qpc_ms(t0, qpc_now());
}
void audio_lock_start()
{
    g_ps3_audio_lock_stretch_us = 0;   // FIX (review of test7): no stretch carried over from the last match
    if (!audio_lock_on() || g.bench) return;
    g_ps3_audio_lock_mute = 0; g_ps3_audio_lock_done = 0; g_ps3_audio_lock_tick_end = -1; ps3_audio_lock_set_target(0);
    audio_lock_wait();
    std::fprintf(stderr, "[net] audio locked to the game tick (6.25 blocks per tick from base %u)\n", g.base);
}
void audio_lock_end()
{
    g_ps3_audio_lock_stretch_us = 0;   // FIX (review of test7): no stretch carried over from the last match
    if (g_ps3_audio_lock_target < 0) return;
    ps3_audio_lock_set_target(-1); g_ps3_audio_lock_mute = 0; g_ps3_audio_lock_tick_end = -1;
    std::fprintf(stderr, "[net] audio lock ended: %llu waits, mean %.2f ms, %llu timeouts\n", (unsigned long long)g_audio_waits, g_audio_waits ? g_audio_wait_ms / g_audio_waits : 0.0, (unsigned long long)g_audio_timeouts);
}
// FIX (rollback determinism, JSP_NET_GUEST_CLOCK=0 turns it off, only with JSP_ROLLBACK_ALLOW_DEBUG=1): the game's main thread reads a clock that advances with the game tick (patch 3006).
// The guest reads the timebase (mftb, 129 sites) and sys_time_get_system_time, both the PC's clock; with the audio locked, the pre-fight intro camera
// still started on different ticks on two copies (tick 879). In a match the main thread's clock is the session start time + 1/30 s per tick + 1 us per read
// within the tick (time still moves for a loop that waits on it); a rollback re-run reads the same times. Other threads keep the real clock.
extern "C" int64_t (*g_ps3_guest_tb_shift)(uint64_t real_tb);
extern "C" void jsp_stepper_lockstep(int on);   // jsp_stepper.cpp
extern "C" void jsp_stepper_lockstep_start(jspnet::HostAbortHandle owner);   // jsp_stepper.cpp: on, with the session's host abort request (jsp_host_abort.h)
extern "C" int jsp_stepper_lockstep_stretch_us(uint32_t us);   // jsp_stepper.cpp: the time-sync stretch of the next lockstep period (0 = lockstep clock off)
extern "C" int jsp_stepper_lockstep_failed(void);   // jsp_stepper.cpp: 1 = the guest took no vblank for 60 s of real ack waiting (drains excluded); cleared by jsp_stepper_lockstep(0)
extern "C" void jsp_stepper_rerun_tick(uint32_t tick, int log);   // jsp_stepper.cpp: DIAGNOSTIC, a re-run tick was granted
extern "C" volatile int g_jsp_main_stage;   // jsp_stepper.cpp: DIAGNOSTIC, where the main thread is in the boundary (the re-run stall lines name it)
extern "C" uint64_t ppu_timebase_real_now(void);
std::atomic<DWORD> g_vc_tid{0}; uint64_t g_vc_t0 = 0; uint32_t g_vc_reads = 0; uint64_t g_vc_total_reads = 0;
constexpr uint64_t kTbPerTick = 79800000ull / 30;   // 2,660,000 timebase ticks
// DIAGNOSTIC (always on while the hook is set, cheap): which other threads read the guest clock in a match, and how often (printed at the end).
struct ClockReader { std::atomic<DWORD> tid{0}; std::atomic<uint64_t> n{0}; };
ClockReader g_clock_readers[64];
void note_clock_reader(DWORD tid)
{
    for (ClockReader& r : g_clock_readers) {
        DWORD cur = r.tid.load(std::memory_order_relaxed);
        if (cur == tid) { r.n.fetch_add(1, std::memory_order_relaxed); return; }
        if (cur == 0) { DWORD z = 0; if (r.tid.compare_exchange_strong(z, tid) || z == tid) { r.n.fetch_add(1, std::memory_order_relaxed); return; } }
    }
}
extern "C" int ps3_ppu_thread_view(uint32_t tid, uint64_t* out, char* name);   // patch 7916: out[0] = host thread id
extern "C" void ps3_hle_thread_census(uint32_t* kind, uint32_t* id, uint32_t* obj, uint32_t* lr, uint8_t* alive, uint8_t* unreliable, uint32_t* overflows, uint32_t* unbalanced);
void print_clock_readers()
{
    for (ClockReader& r : g_clock_readers) {
        const DWORD tid = r.tid.load(); if (!tid) break;
        char nm[64] = "(not a guest thread)"; uint32_t gt = 0;
        for (uint32_t t = 1; t < 65; t++) { uint64_t o[5] = {}; char n2[64] = {}; if (ps3_ppu_thread_view(t, o, n2) && (DWORD)o[0] == tid) { std::snprintf(nm, sizeof nm, "%s", n2); gt = t; break; } }
        std::fprintf(stderr, "[net] clock reads in the match: host tid %lu guest tid %u (%s): %llu%s\n", (unsigned long)tid, gt, nm, (unsigned long long)r.n.load(),
                     tid == g_vc_tid.load() ? " (main thread: game clock)" : "");
        r.tid.store(0); r.n.store(0);
    }
}
// FIX (rollback determinism, JSP_NET_CRI_LOCK=0 turns it off, only with JSP_ROLLBACK_ALLOW_DEBUG=1): the sound library's server thread (guest "CRI Server Manager", tid 17) is the only other thread
// that reads the clock in a match (13,000 reads in a fight, the main thread 2,000-3,000): it sleeps (sys_timer_usleep from 0x004D4F2C), reads the time, runs the
// library's timers (voice cues; the fight's idle camera cut waits on one), and sleeps again, on the PC's clock. Two copies started that camera cut 23-25 ticks
// apart with every input equal. In a match its sleep waits for the game instead (patch 3006, g_ps3_usleep_hook): at every tick boundary the game releases
// it for exactly one cycle, with the clock at the tick's time, and waits until it sleeps again before the tick runs.
extern "C" int (*g_ps3_usleep_hook)(ppu_context* ctx, uint64_t usec);
uint64_t g_regs_saved = 0, g_regs_restored = 0, g_regs_skipped = 0, g_regs_allow = 0;
uint64_t g_regs_hold_fail = 0, g_regs_raced = 0;   // FIX (test16): helper threads that could not be held; DIAGNOSTIC: copies during which the marker changed (only without the hold)
bool regs_hold_on();   // below
std::atomic<bool> g_net_quit{false};   // FIX (test16 review): the window is closing (jsp_net_quitting): waits that keep the PCs in step stop at once
void regs_prime();    // below
double g_hold_ms = 0; uint64_t g_holds = 0, g_hold_renders = 0;   // FIX (hold at the boundary while no tick may run): totals for the end line   // helper thread registers (regs_save / regs_restore below)
std::atomic<bool> g_cri_on{false}; std::atomic<uint32_t> g_cri_go{0}, g_cri_ack{0}; std::atomic<int> g_cri_parked{0}; std::atomic<DWORD> g_cri_tid{0};
HANDLE g_cri_ev = nullptr; uint64_t g_cri_cycles = 0, g_cri_timeouts = 0; double g_cri_wait_ms = 0;
int cri_per_tick();   // below
int cri_parts() { return audio_lock_on() ? cri_per_tick() : 1; }   // the cycles per tick that really run (the parts need the audio tick lock)
int cri_usleep_hook(ppu_context* c, uint64_t usec)
{
    if ((uint32_t)c->lr != 0x004D4F30u || !g_cri_on.load()) return 0;
    { static std::atomic<int> logged{0}; if (!logged.exchange(1))   // DIAGNOSTIC (once per process): the server's own sleep, what CRI's server_frequency asks for
        std::fprintf(stderr, "[net] sound server sleeps %llu us at its first wait in a match (%.1f Hz); the lock runs it %d times per tick (%d Hz)\n", (unsigned long long)usec,
                     usec ? 1e6 / (double)usec : 0.0, cri_parts(), 30 * cri_parts()); }
    g_cri_tid.store(GetCurrentThreadId());
    const uint32_t my = g_cri_go.load();
    g_cri_ack.store(my); g_cri_parked.store(1);
    while (g_cri_on.load() && g_cri_go.load() == my) WaitForSingleObject(g_cri_ev, 5);
    g_cri_parked.store(0);
    return 1;
}
bool cri_lock_on() { static const bool v = [] { char b[8] = {}; const char* g = gated_get("JSP_NET_CRI_LOCK", b, sizeof b); return !(g && g[0] == '0'); }(); return v; }
void cri_wait(uint32_t want, double budget_ms)
{
    const int64_t t0 = qpc_now();
    for (int spins = 0; !(g_cri_ack.load() == want && g_cri_parked.load()); spins++) {
        if (qpc_ms(t0, qpc_now()) > budget_ms) { if (g_cri_timeouts++ < 5) std::fprintf(stderr, "[net] sound server lock: no cycle within %.0f ms (released %u, done %u)\n", budget_ms, want, g_cri_ack.load()); break; }
        if (spins > 50) { Sleep(0); if ((spins & 63) == 0) g.sess.poll(); }
    }
    g_cri_wait_ms += qpc_ms(t0, qpc_now());
}
// FIX (rollback determinism, with the sound server lock): the sound library's file threads ("CRI FS File Access" x4, "CRI FS Data Decompression",
// "CRI FS Memory File System") stream voice and music data from disk; a read finishes when the PC's disk is done, so a voice that has to wait for its data
// ended 6 ticks apart on two copies (camera cut at tick 2355 vs 2361, every input equal, sound server already per tick). At every boundary, before and after
// the server's cycle, the game waits until each of them sits in its idle wait (lr 0x004D3D4C, the lwcond wait of the CRI servers) on two samples in a row:
// a read started in one tick is always finished before the next one runs.
uint32_t g_fs_tids[16]; int g_fs_n = 0; uint64_t g_fs_waits = 0, g_fs_timeouts = 0; double g_fs_wait_ms = 0, g_fs_wait_max = 0;
// FIX (test14, rollback determinism, JSP_NET_FS_EXACT=0 turns it off; jsp_fs_idle.h): the exact idle test. A file thread in its wait may already have a
// request posted (sys_lwcond_wait is a 1 ms poll in the toolkit and the CRI event set signals its lwcond, lr 0x004D3EBC); patch 7950 counts every lwcond
// signal and records the counter each wait went in with, patch 7951 counts SPU job starts. DIAGNOSTIC (always): what held each wait, passes that found a
// request already posted, late pickups (one line per match).
jfi::Mode fs_mode() { static const jfi::Mode m = [] { char e[8] = {}, d[8] = {}; jsp_setting_get("JSP_NET_FS_EXACT", e, sizeof e); jsp_setting_get("JSP_NET_FS_MID", d, sizeof d); return jfi::resolve(e, d); }(); return m; }
jfi::Stats g_fs_stats; jfi::PassMark g_fs_pass;
uint64_t g_fs_lwc0[3] = {}; uint32_t g_fs_push0 = 0;   // the lwcond totals and SPU job starts at the match start (the end line prints the match's share)
void fs_find_threads()
{
    g_fs_n = 0;
    g_regs_allow = 0;
    regs_prime();   // FIX (test16 review): the hold's settings are read here, never first inside a hold
    for (uint32_t t = 1; t < 65; t++) { uint64_t o[5] = {}; char nm[64] = {}; if (!ps3_ppu_thread_view(t, o, nm)) continue;
        if (!std::strncmp(nm, "CRI", 3)) g_regs_allow |= jtb::thread_bit(t);   // the register save / restore covers the sound library's threads only (a shared wait wrapper)
        if (!std::strncmp(nm, "CRI FS", 6) && g_fs_n < 16) g_fs_tids[g_fs_n++] = t; }
    std::fprintf(stderr, "[net] sound library file threads: %d (guest tids", g_fs_n);
    for (int i = 0; i < g_fs_n; i++) std::fprintf(stderr, " %u", g_fs_tids[i]);
    std::fprintf(stderr, ")\n");
}
extern "C" uint32_t jsp_snapshot_spu_busy(void);   // jsp_snapshot.cpp: SPU jobs in flight (job chains, HLE queue, the job server's dispatched records)
extern "C" void jsp_snapshot_spu_busy_parts(uint32_t* out3);   // jsp_snapshot.cpp: the same, in its three parts
extern "C" int ps3_lwcond_thread_view(uint32_t tid, uint32_t* out, int64_t* woke_qpc);   // patch 7950: a thread's latest lwcond wait record
extern "C" int ps3_lwcond_thread_wakes(uint32_t tid, int64_t* out, int max, uint32_t* total);   // patch 7950: its latest signalled-wake times, newest first
extern "C" void ps3_lwcond_bump(uint32_t lwcond_ea);   // patch 7950: a host-side signal (after a restore rewrote the guest's predicate)
extern "C" void ps3_lwcond_totals(uint64_t* out);   // patch 7950: signals, waits entered, signalled wakes (all lwconds, since start)
extern "C" int ps3_lwcond_wake_on(void);            // patch 7952: PS3_LWCOND_WAKE=1 (a real wake instead of the 1 ms poll)
extern "C" unsigned ps3_spu_job_push_count(void);   // patch 7951: SPU jobs started since start
extern "C" volatile uint32_t g_vm_layout_gen;        // vm.h: bumped by every guest commit or protection change
// FIX (test14 review): the CRI event's flag word is read from the port thread while the guest runs, so only from a committed, readable guest page. The
// answer is cached per page with the guest layout generation (VirtualQuery on the guest reservation costs about 0.2 ms; the events are long-lived).
bool guest_word_readable(uint32_t ea)
{
    struct Ent { uint32_t page = 0xFFFFFFFFu, gen = 0; bool ok = false; };
    static Ent cache[16];
    const uint32_t pg = ea >> 12, gen = g_vm_layout_gen;
    if ((ea & 0xFFFu) > 0xFFCu) return false;   // the word straddles a page: not read
    Ent& e = cache[pg & 15u];
    if (e.page == pg && e.gen == gen) return e.ok;
    MEMORY_BASIC_INFORMATION mi{};
    const bool ok = VirtualQuery(vm_base + ((uint64_t)pg << 12), &mi, sizeof mi) && mi.State == MEM_COMMIT && mi.Protect && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS));
    e.page = pg; e.gen = gen; e.ok = ok;
    return ok;
}
// FIX (rollback determinism): SPU jobs (the sound library decodes on them) also finish on the PC's timing: the barrier waits for them too (two copies were
// still 2 ticks apart on the camera cut with the file threads idle at every boundary).
// One look: the SPU job counter, the SPU parts (a busy SPU ends the look there, as before: no census), then the census, the file threads' wait records and,
// for a thread in the CRI event wait, the event's flag word (jsp_fs_idle.h).
void fs_look(jfi::Look* l)
{
    l->spu_push = ps3_spu_job_push_count();
    uint32_t sp[3] = {}; jsp_snapshot_spu_busy_parts(sp);
    l->spu_chain = sp[0]; l->spu_jq = sp[1]; l->spu_js = sp[2]; l->n = g_fs_n; l->threads = false;
    if (jfi::spu_busy(*l)) return;
    static uint32_t kind[65], id[65], obj[65], lr[65]; static uint8_t alive[65], unrel[65]; uint32_t ov = 0, ub = 0;
    ps3_hle_thread_census(kind, id, obj, lr, alive, unrel, &ov, &ub);
    for (int i = 0; i < g_fs_n; i++) {
        const uint32_t t = g_fs_tids[i]; jfi::Thr& x = l->t[i];
        x.alive = alive[t] != 0; x.kind = kind[t]; x.lr = lr[t]; x.obj = obj[t];
        uint32_t v[5] = {}; int64_t wt = 0;   // read after the marker: a signal since the thread's entry shows here (jsp_fs_idle.h, stale records)
        x.rec = ps3_lwcond_thread_view(t, v, &wt) && v[2] != 0; x.rec_ea = v[0]; x.rec_seq = v[1]; x.sig_now = v[4];
        x.flag_known = false; x.flag = 0;
        if (jfi::in_wait(x) && x.obj >= 0x10000u && guest_word_readable(x.obj + jfi::kCriEventFlag)) { x.flag = vm_read32(x.obj + jfi::kCriEventFlag); x.flag_known = true; }
    }
    l->threads = true;
}
// DIAGNOSTIC (late pickups): each file thread's signalled-wake count and the times of its latest ones (patch 7950 keeps 16 per thread)
struct FsWakes { uint32_t n[16] = {}; int64_t ring[16][jfi::kWakeRing] = {}; int nring[16] = {}; };
void fs_wakes(FsWakes* w)
{
    for (int i = 0; i < g_fs_n; i++) w->nring[i] = ps3_lwcond_thread_wakes(g_fs_tids[i], w->ring[i], jfi::kWakeRing, &w->n[i]);
}
int64_t fs_pickup_window() { static const int64_t w = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return (int64_t)(f.QuadPart / 500); }(); return w; }   // 2 ms in QPC ticks
void fs_check_pickups()   // DIAGNOSTIC: signalled wakes within 2 ms after the latest pass (a pass before the tick is checked at the next boundary)
{
    if (!g_fs_pass.valid) return;
    static FsWakes w; fs_wakes(&w);
    jfi::check_pickups(g_fs_pass, g_fs_stats.pick, w.n, w.ring, w.nring, g_fs_n, fs_pickup_window());
}
// FIX (test14 review, rollback determinism): a restore rewrites guest memory, so a CRI event's flag can come back set with no signal (a read posted in the
// saved tick's last millisecond). Every file thread's lwcond counter is bumped: each counts as "posted" until it went through its flag check again.
void fs_after_restore()
{
    if (!g_cri_on.load()) return;
    uint32_t done[16]; int nd = 0;
    for (int i = 0; i < g_fs_n; i++) {
        uint32_t v[5] = {}; int64_t wt = 0;
        if (!ps3_lwcond_thread_view(g_fs_tids[i], v, &wt) || !v[0]) continue;
        bool seen = false; for (int j = 0; j < nd; j++) seen |= done[j] == v[0];
        if (!seen) { ps3_lwcond_bump(v[0]); done[nd++] = v[0]; }
    }
    g_fs_stats.restores++;
}
void fs_wait()
{
    const int64_t t0 = qpc_now();
    fs_check_pickups();   // the previous pass's pickups
    jfi::Look a, b; bool timed_out = false;   // the loop is jfi::run_wait (host-tested): two looks in a row pass, 500 ms at most whichever test
    double held[jfi::kMaxFs] = {};
    const jfi::Verdict last = jfi::run_wait([](jfi::Look* l) { fs_look(l); }, [t0] { return qpc_ms(t0, qpc_now()); }, [] { YieldProcessor(); },
                                            [](int spins) { if (spins > 20) { Sleep(0); if ((spins & 63) == 0) g.sess.poll(); } }, fs_mode().exact, 500.0, a, b, &timed_out, held);
    if (timed_out && g_fs_timeouts++ < 5) std::fprintf(stderr, "[net] file threads still busy after 500 ms at tick %u (%s)\n", g.done_now, jfi::cause_name(last.cause));
    const int64_t t1 = qpc_now();
    const double ms = qpc_ms(t0, t1); g_fs_waits++; g_fs_wait_ms += ms; if (ms > g_fs_wait_max) g_fs_wait_max = ms;
    g_fs_stats.add(last, timed_out, ms, held);
    if (!timed_out) {   // DIAGNOSTIC: a pass that found a thread with a request already posted (the leaky test only), and the mark for the pickups
        const int pend = jfi::pending_at_pass(b);
        if (pend) { g_fs_stats.pending_passes++; g_fs_stats.pending_threads += (uint64_t)pend; }
        static FsWakes w; fs_wakes(&w);
        jfi::mark_pass(g_fs_pass, t1, b, w.n, g_fs_n);
    }
}
// FIX (choppy fight audio, JSP_NET_CRI_PER_TICK, default 2): CRI's manual says its server must run at least server_frequency times a second (60 by
// default) or playing sound cuts out, and buffers are sized from that rate. Once per 30 Hz tick, 64% of the blocks the game handed over in a fight were
// exact silence (per 4 ticks: 9 blocks with sound, then 16 empty), menus 0-3%. Now the boundary mixes the tick's blocks in N parts with a server cycle
// after each part, at the tick's time minus the part of the tick still to come: the same steps on every PC and in a re-run (a function of the tick).
std::atomic<int64_t> g_cri_sub_tb{0};   // the server's clock offset within the tick (0 or negative), read by guest_tb_shift
int cri_per_tick() { static const int v = [] { char b[8] = {}; int n = 2; if (jsp_setting_get("JSP_NET_CRI_PER_TICK", b, sizeof b) && b[0]) n = std::atoi(b); return n < 1 ? 1 : n > 4 ? 4 : n; }(); return v; }
// wait_after = false (FIX test14, JSP_NET_FS_MID=0, the default with the exact test): a middle cycle skips its second file wait; the wait before the next
// cycle covers it (only the host audio target and the audio wait run in between: no guest work).
void cri_cycle(int64_t sub_tb = 0, bool wait_after = true)   // boundary, before a tick runs (live or re-run): one server cycle at this tick's time (+ sub_tb, 0 or negative)
{
    if (!g_cri_on.load()) return;
    fs_wait();   // reads started in the tick before are done
    const uint32_t want = g_cri_go.load() + 1;
    g_cri_sub_tb.store(sub_tb);   // the cycle's time within the tick (the go store below publishes it)
    g_cri_go.store(want); SetEvent(g_cri_ev);
    cri_wait(want, 250.0);
    g_cri_cycles++;
    if (wait_after) fs_wait();   // reads the cycle started are done
    else g_fs_stats.mid_skipped++;
}
void cri_lock_start()
{
    if (!cri_lock_on() || g.bench) return;
    if (!g_cri_ev) g_cri_ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_cri_sub_tb.store(0); g_cri_go.store(0); g_cri_ack.store(0xFFFFFFFFu); g_cri_parked.store(0); g_cri_cycles = g_cri_timeouts = 0; g_cri_wait_ms = 0;
    g_ps3_usleep_hook = cri_usleep_hook;
    fs_find_threads(); g_fs_waits = g_fs_timeouts = 0; g_fs_wait_ms = g_fs_wait_max = 0;
    g_fs_stats = jfi::Stats{}; g_fs_pass = jfi::PassMark{}; ps3_lwcond_totals(g_fs_lwc0); g_fs_push0 = ps3_spu_job_push_count();
    std::fprintf(stderr, "[net] sound barrier: %s idle test (JSP_NET_FS_EXACT), middle file wait %s (JSP_NET_FS_MID), lwcond wake %s (PS3_LWCOND_WAKE); %s\n",
                 fs_mode().exact ? "exact" : "leaky (old)", fs_mode().mid ? "kept" : "skipped", ps3_lwcond_wake_on() ? "on" : "off (1 ms poll)",
                 jfi::switch_text(fs_mode(), ps3_lwcond_wake_on() != 0, cri_per_tick()).c_str());
    g_cri_on.store(true);
    cri_wait(0, 1500.0);   // its current sleep (at most 1 s) ends, and the next one is ours
    std::fprintf(stderr, "[net] sound server runs %d cycle%s per game tick%s\n", cri_parts(), cri_parts() > 1 ? "s" : "", g_cri_parked.load() ? "" : " (NOT parked yet: it was not seen sleeping within 1.5 s)");
}
void cri_lock_end()
{
    if (!g_cri_on.load()) return;
    g_cri_on.store(false); SetEvent(g_cri_ev);
    std::fprintf(stderr, "[net] sound server lock ended: %llu cycles, mean wait %.2f ms, %llu timeouts\n", (unsigned long long)g_cri_cycles, g_cri_cycles ? g_cri_wait_ms / g_cri_cycles : 0.0, (unsigned long long)g_cri_timeouts);
    std::fprintf(stderr, "[net] helper thread registers: saved at %llu ticks, written back %llu times, %llu not (not parked in the same wait, or no save); hold %s, %llu could not be held, %llu raced (moved during a copy)\n", (unsigned long long)g_regs_saved, (unsigned long long)g_regs_restored, (unsigned long long)g_regs_skipped, regs_hold_on() ? "on" : "OFF", (unsigned long long)g_regs_hold_fail, (unsigned long long)g_regs_raced);
    std::fprintf(stderr, "[net] waits for a tick at the boundary: %llu, %.0f ms in all, %llu render-only frames after 400 ms\n", (unsigned long long)g_holds, g_hold_ms, (unsigned long long)g_hold_renders);
    std::fprintf(stderr, "[net] file thread waits: %llu, mean %.3f ms, max %.1f ms, %llu timeouts\n", (unsigned long long)g_fs_waits, g_fs_waits ? g_fs_wait_ms / g_fs_waits : 0.0, g_fs_wait_max, (unsigned long long)g_fs_timeouts);
    fs_check_pickups();
    uint32_t eas[16] = {};   // DIAGNOSTIC (test14 review): which file threads share an lwcond (a shared CRI event)
    for (int i = 0; i < g_fs_n; i++) { uint32_t v[5] = {}; int64_t wt = 0; if (ps3_lwcond_thread_view(g_fs_tids[i], v, &wt) && v[2]) eas[i] = v[0]; }
    std::fprintf(stderr, "[net] file thread lwconds: %s\n", jfi::lwcond_groups(g_fs_tids, eas, g_fs_n).c_str());
    uint64_t lw[3] = {}; ps3_lwcond_totals(lw);
    std::fprintf(stderr, "[net] %s (%s test); lwcond signals %llu, waits entered %llu, signalled wakes %llu, SPU job starts %u in the match\n",
                 g_fs_stats.line(g_fs_tids, g_fs_n).c_str(), fs_mode().exact ? "exact" : "leaky", (unsigned long long)(lw[0] - g_fs_lwc0[0]),
                 (unsigned long long)(lw[1] - g_fs_lwc0[1]), (unsigned long long)(lw[2] - g_fs_lwc0[2]), ps3_spu_job_push_count() - g_fs_push0);
}
int64_t guest_tb_shift(uint64_t real)
{
    if (clock_diag()) note_clock_reader(GetCurrentThreadId());
    if (g_cri_on.load(std::memory_order_relaxed) && GetCurrentThreadId() == g_cri_tid.load(std::memory_order_relaxed))   // the sound server: the tick's time, exactly
        return (int64_t)(g_vc_t0 + (uint64_t)(g.done_now - g.base) * kTbPerTick - real) + g_cri_sub_tb.load(std::memory_order_relaxed);
    if (GetCurrentThreadId() != g_vc_tid.load(std::memory_order_relaxed)) return 0;
    const uint64_t vt = g_vc_t0 + (uint64_t)(g.done_now - g.base) * kTbPerTick + (uint64_t)(++g_vc_reads) * 80;
    g_vc_total_reads++;
    return (int64_t)(vt - real);
}
bool guest_clock_on() { static const bool v = [] { char b[8] = {}; const char* g = gated_get("JSP_NET_GUEST_CLOCK", b, sizeof b); return !(g && g[0] == '0'); }(); return v; }
void guest_clock_start()
{
    if (!guest_clock_on() || g.bench) return;
    g_vc_t0 = ppu_timebase_real_now(); g_vc_reads = 0; g_vc_total_reads = 0;
    g_vc_tid.store(GetCurrentThreadId());
    g_ps3_guest_tb_shift = guest_tb_shift;
    std::fprintf(stderr, "[net] game clock follows the game tick on the main thread (tid %lu)\n", (unsigned long)GetCurrentThreadId());
}
void guest_clock_end()
{
    if (!g_ps3_guest_tb_shift) return;
    g_ps3_guest_tb_shift = nullptr;
    print_clock_readers();
    g_vc_tid.store(0);
    std::fprintf(stderr, "[net] game clock back to the PC clock: %llu main-thread reads in the match\n", (unsigned long long)g_vc_total_reads);
}
// FIX (rollback determinism, JSP_NET_THREAD_REGS=0 turns it off, only with JSP_ROLLBACK_ALLOW_DEBUG=1): a rollback restores guest memory, not the registers of the helper threads. A thread parked
// in a wait loop keeps loop values in registers (the sound server's last time and counters): after a rollback it went on with the values of the undone
// timeline, so its timers came out differently with each PC's own rollback history (camera cut 2-8 ticks apart, the copies at 452 and 310 rollbacks). At
// every save the registers of each helper thread parked in an HLE wait are copied (patch 3006, ps3_ppu_thread_ctx); a rollback writes them back to every
// thread that is parked in the same wait (same call site) again. At the boundary those threads are held: the sound server in its lock, the audio thread
// waiting for blocks the mix thread only mixes when asked, the file threads idle.
extern "C" ppu_context* ps3_ppu_thread_ctx(uint32_t tid);
struct ThrRegs { uint32_t kind, lr; uint64_t gpr[32]; double fpr[32]; u128 vr[32]; uint32_t cr, xer, fpscr, vscr; uint64_t lrr, ctr; };
struct TickRegs { uint32_t tick = 0xFFFFFFFFu; uint64_t mask = 0; ThrRegs t[65]; };
constexpr int kRegRing = 16;
TickRegs* g_regs = nullptr;
bool thread_regs_on() { static const bool v = [] { char b[8] = {}; const char* g = gated_get("JSP_NET_THREAD_REGS", b, sizeof b); return !(g && g[0] == '0'); }(); return v; }
// FIX (test16, root cause of the t15-e 2v2 host crash "stuck calling 0x0000000F", research/CRIFS_ROOT_CAUSE.md; JSP_NET_REGS_HOLD=0 = the test15 way, only with
// JSP_ROLLBACK_ALLOW_DEBUG=1): the save and the write-back ran while the CRI threads were running. Their wait is the toolkit's 1 ms lwcond poll, so a "parked"
// thread leaves it and runs guest code about 1000 times a second; a thread that left between the census and the copy got registers of another frame (r31 of
// the CRI wait in the server loop: it called through the event's lwmutex owner word, 0x0000000F). Now the threads to save / write back are suspended first
// (jth::Hold), the census is read with them stopped, the copy is done, and only then do they run again; "the same wait" also needs the same r1 (jrg::regs_skip_kind).
bool regs_hold_on() { static const bool v = [] { char b[8] = {}; const char* g = gated_get("JSP_NET_REGS_HOLD", b, sizeof b); return !(g && g[0] == '0'); }(); return v; }
// TEST (repro, only with JSP_ROLLBACK_ALLOW_DEBUG=1): JSP_NET_REGS_RACE_US=N waits N us between the census and the copy (save and write-back). With the hold off
// a CRI thread can leave its wait inside the gap (the race of the t15-e crash, minutes instead of days); with the hold on it cannot move.
uint32_t regs_race_us() { static const uint32_t v = [] { char b[16] = {}; const char* g = gated_get("JSP_NET_REGS_RACE_US", b, sizeof b); const long n = g && *g ? std::atol(g) : 0; return (uint32_t)(n < 0 ? 0 : n > 20000 ? 20000 : n); }(); return v; }
// FIX (test16 review, blocker): every setting is read BEFORE the hold. The two above are function-local statics whose first call reads a setting (settings
// mutex, heap, getenv); a held CRI thread can own one of those locks, and the sim thread would then wait forever inside the hold. regs_prime() runs them at
// the match start (fs_find_threads), and regs_save / regs_restore read them again into locals before jth::Hold; the hold region uses only those locals,
// the toolkit's lock-free tables (ps3_ppu_thread_view / _ctx, ps3_hle_thread_census), QueryPerformanceCounter and static PODs.
void regs_prime() { (void)regs_hold_on(); (void)regs_race_us(); (void)thread_regs_on(); (void)qpc_ms(0, 0); }
void regs_race_gap(uint32_t us) { if (!us) return; const int64_t t0 = qpc_now(); while (qpc_ms(t0, qpc_now()) * 1000.0 < (double)us) YieldProcessor(); }
// Suspends the alive guest threads of `mask` (bit tid - 1 set in *held for each one held). No stdio, no allocation.
void regs_hold(jth::Hold& h, uint64_t mask, uint64_t* held, bool hold_on)
{
    *held = 0;
    for (uint32_t t = 1; t < 65; t++) {
        if (!jtb::has_thread(mask, t)) continue;
        uint64_t o[5] = {}; char nm[64];
        if (!ps3_ppu_thread_view(t, o, nm)) continue;
        if (!hold_on) { *held |= jtb::thread_bit(t); continue; }   // the test15 way: counted as held, nothing suspended
        if (h.add((DWORD)o[0])) *held |= jtb::thread_bit(t); else g_regs_hold_fail++;
    }
}
struct RegsCensus { uint32_t kind[65], id[65], obj[65], lr[65]; uint8_t alive[65], unrel[65]; };
void regs_census(RegsCensus* c) { uint32_t ov = 0, ub = 0; ps3_hle_thread_census(c->kind, c->id, c->obj, c->lr, c->alive, c->unrel, &ov, &ub); }
void regs_save(uint32_t tick)
{
    if (g.bench || !thread_regs_on()) return;
    if (!g_regs) g_regs = new TickRegs[kRegRing];
    TickRegs& R = g_regs[tick % kRegRing]; R.tick = tick; R.mask = 0;
    static RegsCensus C, C2; uint64_t held = 0;
    const bool hold_on = regs_hold_on(); const uint32_t race_us = regs_race_us();   // FIX (test16 review): settings are read before the hold, never inside it
    jth::Hold h; regs_hold(h, g_regs_allow, &held, hold_on);   // nothing below may print, allocate, lock or read a setting until h.release()
    regs_census(&C);
    regs_race_gap(race_us);
    for (uint32_t t = 1; t < 65; t++) {
        if (!jtb::has_thread(g_regs_allow, t) || !jrg::regs_save_ok(jtb::has_thread(held, t), C.alive[t] != 0, C.kind[t], C.unrel[t] != 0)) continue;   // running guest code, unreliable or not held: nothing safe to take
        ppu_context* c = ps3_ppu_thread_ctx(t); if (!c) continue;
        ThrRegs& r = R.t[t]; r.kind = C.kind[t]; r.lr = C.lr[t];
        std::memcpy(r.gpr, c->gpr, sizeof r.gpr); std::memcpy(r.fpr, c->fpr, sizeof r.fpr); std::memcpy(r.vr, c->vr, sizeof r.vr);
        r.cr = c->cr; r.xer = c->xer; r.fpscr = c->fpscr; r.vscr = c->vscr; r.lrr = c->lr; r.ctr = c->ctr;
        R.mask |= jtb::thread_bit(t);
    }
    regs_census(&C2);   // DIAGNOSTIC: a marker that changed while its registers were copied (never with the hold): that save is dropped
    for (uint32_t t = 1; t < 65; t++) if (jtb::has_thread(R.mask, t) && (C2.kind[t] != C.kind[t] || C2.lr[t] != C.lr[t])) { R.mask &= ~jtb::thread_bit(t); g_regs_raced++; }
    h.release();
    g_regs_saved++;
}
// DIAGNOSTIC (test13, room 38: three PCs each skipped one write-back at the rollback that preceded the desync, and the log could not say which thread): every skip
// is logged (the first kRegsSkipLines of a match, then a count) with the tick, the depth, the thread and its marker kind, caller lr and r1 at the save and now.
constexpr uint32_t kRegsSkipLines = 16;
uint32_t g_regs_skip_lines = 0;
void regs_skip_line(uint32_t tick, uint32_t t, jrg::RegSkip why, uint32_t kind_was, uint32_t lr_was, uint32_t kind_now, uint32_t lr_now, uint64_t sp_was = 0, uint64_t sp_now = 0)
{
    if (g_regs_skip_lines++ >= kRegsSkipLines) { if (g_regs_skip_lines == kRegsSkipLines + 1) std::fprintf(stderr, "[net] helper thread registers: further skips in this match not shown (count in the end line)\n"); return; }
    char nm[64] = "-"; uint64_t o[5] = {};
    if (t && !ps3_ppu_thread_view(t, o, nm)) std::snprintf(nm, sizeof nm, "(gone)");
    std::fprintf(stderr, "[net] helper thread registers NOT written back: rollback to tick %u (session tick %u, %u deep), tid %u \"%s\": %s; at the save kind %u lr 0x%08X sp 0x%08X, now kind %u lr 0x%08X sp 0x%08X\n",
                 tick, tick - g.base, g.done_now - tick, t, nm, jrg::regs_skip_name(why), kind_was, lr_was, (uint32_t)sp_was, kind_now, lr_now, (uint32_t)sp_now);
}
uint32_t regs_restore(uint32_t tick)   // returns the write-backs skipped by this rollback (FIX test13: JSP_NET_REGS_SKIP_FAIL acts on it)
{
    if (!g_regs || g.bench) return 0;
    TickRegs& R = g_regs[tick % kRegRing];
    if (R.tick != tick) { g_regs_skipped++; regs_skip_line(tick, 0, jrg::RegSkip::NoSave, 0, 0, 0, 0); return 1; }
    static RegsCensus C, C2; uint64_t held = 0;
    struct Skip { uint32_t t, kind, lr; uint64_t sp; jrg::RegSkip why; };
    static Skip sk[65]; int nsk = 0; uint64_t wrote = 0; uint32_t raced = 0;
    const bool hold_on = regs_hold_on(); const uint32_t race_us = regs_race_us();   // FIX (test16 review): settings are read before the hold, never inside it
    {
        jth::Hold h; regs_hold(h, R.mask, &held, hold_on);   // FIX (test16): nothing below may print, allocate, lock or read a setting until h.release()
        regs_census(&C);
        regs_race_gap(race_us);
        for (uint32_t t = 1; t < 65; t++) {
            if (!jtb::has_thread(R.mask, t)) continue;
            const ThrRegs& r = R.t[t];
            ppu_context* c = ps3_ppu_thread_ctx(t);
            const uint64_t sp_now = c ? c->gpr[1] : 0;
            jrg::RegSkip why = hold_on ? jrg::regs_skip_kind(true, C.alive[t] != 0 && c, jtb::has_thread(held, t), r.kind, r.lr, r.gpr[1], C.kind[t], C.lr[t], sp_now)
                                              : jrg::regs_skip_kind(true, C.alive[t] != 0, r.kind, r.lr, C.kind[t], C.lr[t]);   // the test15 rule (JSP_NET_REGS_HOLD=0)
            if (why == jrg::RegSkip::None && !c) why = jrg::RegSkip::Ended;
            if (why != jrg::RegSkip::None) { if (nsk < 65) sk[nsk++] = {t, C.kind[t], C.lr[t], sp_now, why}; continue; }   // not parked in the same wait: leave it
            std::memcpy(c->gpr, r.gpr, sizeof r.gpr); std::memcpy(c->fpr, r.fpr, sizeof r.fpr); std::memcpy(c->vr, r.vr, sizeof r.vr);
            c->cr = r.cr; c->xer = r.xer; c->fpscr = r.fpscr; c->vscr = r.vscr; c->lr = r.lrr; c->ctr = r.ctr;
            wrote |= jtb::thread_bit(t);
        }
        regs_census(&C2);   // DIAGNOSTIC: a thread whose marker changed during its write-back got registers of another frame (never with the hold)
        for (uint32_t t = 1; t < 65; t++) if (jtb::has_thread(wrote, t) && (C2.kind[t] != C.kind[t] || C2.lr[t] != C.lr[t])) { raced++; g_regs_raced++; }
        h.release();
    }
    uint32_t skipped = 0;
    for (int i = 0; i < nsk; i++) { const ThrRegs& r = R.t[sk[i].t]; g_regs_skipped++; skipped++; regs_skip_line(tick, sk[i].t, sk[i].why, r.kind, r.lr, sk[i].kind, sk[i].lr, r.gpr[1], sk[i].sp); }
    for (uint32_t t = 1; t < 65; t++) if (jtb::has_thread(wrote, t)) g_regs_restored++;
    if (raced) std::fprintf(stderr, "[net] helper thread registers: %u thread(s) left their wait DURING the write-back at the rollback to tick %u (registers of another frame)\n", raced, tick);
    return skipped;
}
// FIX (test13, JSP_NET_REGS_SKIP_FAIL=1, off by default): a skipped write-back ends the fight (as a refused restore) instead of going on with a helper thread that
// keeps registers of the undone timeline. Off by default: it is found AFTER the memory went back (it cannot be refused before), its cause (a race with a thread
// woken after the gate, or a real move) is not known yet, and in 7 field match ends it happened only in room 38 (once on 3 PCs). The log lines above come first.
bool regs_skip_fail_on() { static const bool v = [] { char b[8] = {}; return jsp_setting_get("JSP_NET_REGS_SKIP_FAIL", b, sizeof b) && b[0] == '1'; }(); return v; }

// FIX (test13, room 34; JSP_NET_NULLCALL_GUARD=0 turns it off): after a rollback a job worker looped on NULL indirect calls (the toolkit's guard returns from each
// with r3 untouched, so the loop never ends), the commit gate then waited its whole 15 s budget for a worker that never parks, and the session ended for all 4 PCs.
// An indirect-call hook (patch 0500, chained in front of the hooks already set) counts NULL calls per thread between two tick boundaries; at kNullCallsPerTick
// it raises a flag. The commit / restore gate gives up on it at once (jsp_snapshot_ext_set_stop_hook) and the boundary ends the match with one log line.
extern "C" int (*g_ppu_icall_hook)(uint32_t target, uint64_t* gpr);   // patch 0500
std::atomic<int (*)(uint32_t, uint64_t*)> g_nc_prev{nullptr}; bool g_nc_installed = false;
std::atomic<bool> g_nc_armed{false}; std::atomic<uint32_t> g_nc_epoch{0}; std::atomic<int> g_nc_storm{0}; bool g_nc_said = false;
std::atomic<DWORD> g_nc_host_tid{0}; std::atomic<uint32_t> g_nc_r3{0};
// FIX (test15, t15-e 2v2 host crash: "[ppu] FATAL: stuck calling 0x0000000F (2000 times) -- aborting run", CRI FS thread lr 0x004D435C, in a rollback replay):
// a call to a target jrg::nc_kind() calls Bad (a small integer such as 0x0000000F, a misaligned address) is counted like a NULL call and, while a match runs,
// skipped here (nonzero return, r3 untouched: what the toolkit's unresolved path leaves too), so it never reaches the toolkit's stuck-loop counter, whose exit(3)
// (2000 calls in a row, ps3recomp runtime/ppu/ppu_loader.cpp, not patched) crashed the PC to the desktop. The match then ends as a NULL-call loop (the room stays).
// Outside a match (not armed) and with JSP_NET_NULLCALL_GUARD=0 nothing changes.
// Sticky: once a Bad call was seen in a match, Bad calls stay skipped after the match ended (nullcall_end disarms), as the looping thread goes on looping
// while the room returns to its menu, and the toolkit's counter would abort the process then.
std::atomic<uint32_t> g_nc_target{0}; std::atomic<uint32_t> g_nc_bad{0}; std::atomic<bool> g_nc_bad_said{false}; std::atomic<bool> g_nc_bad_sticky{false};
const char* const kNullCallEnd = "a game thread is stuck calling a NULL function (game state error after a rollback)";
int nc_icall(uint32_t target, uint64_t* gpr)
{
    if (jrg::nc_suspect(target) && !g_nc_armed.load(std::memory_order_relaxed) && g_nc_bad_sticky.load(std::memory_order_relaxed)
        && jrg::nc_kind(target) == jrg::NcKind::Bad) {   // after the match that saw one (see g_nc_bad_sticky): still skipped, not counted
        int (*const prev)(uint32_t, uint64_t*) = g_nc_prev.load(std::memory_order_acquire);
        const int r = prev ? prev(target, gpr) : 0;
        return r ? r : 1;
    }
    if (jrg::nc_suspect(target) && g_nc_armed.load(std::memory_order_relaxed)) {
        const jrg::NcKind k = jrg::nc_kind(target);
        if (k != jrg::NcKind::None) {
            static thread_local jrg::NcThread me;
            const uint32_t ep = g_nc_epoch.load(std::memory_order_relaxed);
            if (jrg::nc_count(me, ep) && !g_nc_storm.load(std::memory_order_relaxed)) {
                g_nc_host_tid.store(GetCurrentThreadId()); g_nc_r3.store((uint32_t)gpr[3]); g_nc_target.store(target);
                g_nc_storm.store(1);
            }
            if (k == jrg::NcKind::Bad) {
                g_nc_bad.fetch_add(1, std::memory_order_relaxed); g_nc_bad_sticky.store(true, std::memory_order_relaxed);
                if (!g_nc_bad_said.exchange(true))
                    std::fprintf(stderr, "[net] bad indirect call target 0x%08X (host tid %lu, r3=0x%08X): skipped and counted as a NULL call while the match runs\n",
                                 target, (unsigned long)GetCurrentThreadId(), (uint32_t)gpr[3]);
                int (*const prev)(uint32_t, uint64_t*) = g_nc_prev.load(std::memory_order_acquire);
                const int r = prev ? prev(target, gpr) : 0;
                return r ? r : 1;   // a chained hook that handles it keeps its answer; else skip (r3 untouched)
            }
        }
    }
    int (*const prev)(uint32_t, uint64_t*) = g_nc_prev.load(std::memory_order_acquire);
    return prev ? prev(target, gpr) : 0;
}
bool nullcall_guard_on() { static const bool v = [] { char b[8] = {}; return !(jsp_setting_get("JSP_NET_NULLCALL_GUARD", b, sizeof b) && b[0] == '0'); }(); return v; }
void nullcall_start()
{
    g_nc_storm.store(0); g_nc_said = false; g_nc_target.store(0); g_nc_bad.store(0); g_nc_bad_said.store(false);
    if (!nullcall_guard_on() || g.bench) return;
    // stays installed (a hook set after it may chain to it). FIX (test13 review): installed again when something cleared the hook (the test-only
    // ICALL_OFF_IN_FIGHT); the chained hook is published before the hook itself (release), so a guest thread never sees ours with a stale chain
    int (*const cur)(uint32_t, uint64_t*) = __atomic_load_n(&g_ppu_icall_hook, __ATOMIC_ACQUIRE);
    if (!g_nc_installed || cur == nullptr) {
        g_nc_prev.store(cur == nc_icall ? nullptr : cur, std::memory_order_relaxed);
        __atomic_store_n(&g_ppu_icall_hook, &nc_icall, __ATOMIC_RELEASE);
        g_nc_installed = true;
    }
    g_nc_armed.store(true);
    jsp_snapshot_ext_set_stop_hook([] { return g_nc_storm.load(); });
}
void nullcall_end() { g_nc_armed.store(false); jsp_snapshot_ext_set_stop_hook(nullptr); }
// At every boundary of a running match: a new epoch; true when a thread hit the limit (the line is printed once per match).
bool nullcall_tick()
{
    g_nc_epoch.fetch_add(1, std::memory_order_relaxed);
    if (!g_nc_storm.load()) return false;
    if (!g_nc_said) {
        g_nc_said = true;
        const DWORD ht = g_nc_host_tid.load(); uint32_t gt = 0; char nm[64] = "(not a guest thread)";
        for (uint32_t t = 1; t < 65; t++) { uint64_t o[5] = {}; char n2[64] = {}; if (ps3_ppu_thread_view(t, o, n2) && (DWORD)o[0] == ht) { gt = t; std::snprintf(nm, sizeof nm, "%s", n2); break; } }
        std::fprintf(stderr, "[net] NULL-call loop: guest tid %u \"%s\" (host tid %lu) made %u NULL indirect calls within one tick (target 0x%08X, r3=0x%08X, at tick %u, %u bad-target calls skipped): the game state is broken, the match ends now (JSP_NET_NULLCALL_GUARD=0 turns this off)\n",
                     gt, nm, (unsigned long)ht, jrg::kNullCallsPerTick, g_nc_target.load(), g_nc_r3.load(), g.done_now, g_nc_bad.load());
    }
    return true;
}

// STRUCTURAL (test13, JSP_NET_LOADER_WAIT=1, OFF by default): the file loader thread (guest "sp_file_server_load_thread", tid 18 in the field logs) is in no
// boundary barrier: a rollback in room 34 found it inside a job that the restored memory had not yet given it. With the switch, the boundary waits (at most
// jrg::kLoaderWaitMs) before the session iteration until the loader sits in its idle wait (lr 0x0052E658) on two samples in a row, so the saves and restores of
// that iteration see it idle; after jrg::kLoaderMissesOff timeouts in a row the wait is off for the match. Off by default: the idle site was confirmed in 2 matches
// only, a loader that the main thread must feed would cost every boundary its timeout, and the waits add hitches during loads (KO cut-ins, the fight end).
extern "C" int ps3_ppu_thread_regs(uint32_t tid, uint64_t* io, int set);   // patch 7916: io[0..17] = r14..r31, io[18] lr, io[19] ctr, io[20] cr, io[21] r1
uint32_t g_ld_tid = 0; jrg::LoaderGate g_ld; double g_ld_wait_ms = 0, g_ld_wait_max = 0;
uint64_t g_ld_word_unknown = 0, g_ld_posted = 0;   // FIX (test16): looks without a readable job word; looks that found a job posted in the idle wait
double g_ld_spent_ms = 0; uint64_t g_ld_budget_out = 0, g_ld_stopped = 0, g_ld_short = 0;   // FIX (test16 review): this iteration's loader waits; waits skipped on a used-up budget; waits stopped by a failure / quit
// FIX (test16, ON by default now; JSP_NET_LOADER_WAIT=0 turns it off): int16-proof-b and crifs-2b-fix each ended on a site refusal of the loader (tid 18 idle at the
// save and in a job at the restore, and the reverse). With the wait the saves see the loader idle, so "busy at the save" cannot happen while the wait is on, and
// the other direction gets the long site wait (jsy::Cfg::idle_lr). The off switch after jrg::kLoaderMissesOff timeouts keeps a loader that never idles from costing every tick.
bool loader_wait_on() { static const bool v = [] { char b[8] = {}; return !(jsp_setting_get("JSP_NET_LOADER_WAIT", b, sizeof b) && b[0] == '0'); }(); return v; }
void loader_start()
{
    g_ld_tid = 0; g_ld = jrg::LoaderGate(); g_ld_wait_ms = g_ld_wait_max = 0; g_ld_word_unknown = g_ld_posted = 0; g_ld_spent_ms = 0; g_ld_budget_out = g_ld_stopped = g_ld_short = 0;
    if (!loader_wait_on() || g.bench) return;
    for (uint32_t t = 1; t < 65; t++) { uint64_t o[5] = {}; char nm[64] = {}; if (ps3_ppu_thread_view(t, o, nm) && !std::strcmp(nm, "sp_file_server_load_thread")) { g_ld_tid = t; break; } }
    std::fprintf(stderr, "[net] loader boundary wait (on; JSP_NET_LOADER_WAIT=0 turns it off): %s\n", g_ld_tid ? ("guest tid " + std::to_string(g_ld_tid)).c_str() : "the loader thread was not found, no wait");
}
bool loader_idle_once()
{
    static uint32_t kind[65], id[65], obj[65], lr[65]; static uint8_t alive[65], unrel[65]; uint32_t ov = 0, ub = 0;
    ps3_hle_thread_census(kind, id, obj, lr, alive, unrel, &ov, &ub);
    // FIX (test16, the exact test, jrg::loader_idle_exact): the job word [r24 + 0x34] of a loader in its idle wait (r24 = io[10]: io[0..17] = r14..r31, patch 7916)
    bool known = false; uint32_t word = 0; const bool at_idle = alive[g_ld_tid] && kind[g_ld_tid] != 0 && lr[g_ld_tid] == jrg::kLoaderIdleLr;
    if (at_idle) {
        uint64_t io[22] = {};
        if (ps3_ppu_thread_regs(g_ld_tid, io, 0)) {
            const uint32_t obj24 = (uint32_t)io[10];
            if (obj24 >= 0x10000u && guest_word_readable(obj24 + jrg::kLoaderJobWord)) { word = vm_read32(obj24 + jrg::kLoaderJobWord); known = true; }
        }
    }
    if (at_idle && !known) g_ld_word_unknown++;   // FIX (test16 review): only a look at the idle site that could not read the word (busy looks never read it)
    if (known && word) g_ld_posted++;
    return jrg::loader_idle_exact(alive[g_ld_tid] != 0, kind[g_ld_tid], lr[g_ld_tid], known, word);
}
// FIX (test16 review, should-fix a): the loader waits of one main-loop iteration share one budget (jrg::kLoaderTickBudgetMs, g_ld_spent_ms); loader_iteration_begin() starts it.
void loader_iteration_begin() { g_ld_spent_ms = 0; }
void loader_wait()
{
    if (!g_ld_tid || g_ld.off) return;
    const double bound = jrg::loader_bound_ms(g_ld_spent_ms);
    if (bound <= 0.0) { g_ld_budget_out++; return; }   // this iteration's budget is used up (a give-up was already said)
    const int64_t t0 = qpc_now(); bool idle = false, stopped = false;
    for (int spins = 0;; spins++) {
        if (loader_idle_once()) { YieldProcessor(); if (loader_idle_once()) { idle = true; break; } }
        if (qpc_ms(t0, qpc_now()) > bound) break;
        if (spins > 20) {
            Sleep(0); if ((spins & 63) == 0) g.sess.poll();
            // FIX (test16 review, should-fix b): a failed session or a closing window ends the wait at once (the boundary then ends the match / the process quits)
            if (jrg::loader_wait_stop(g.sess.failed(), g_net_quit.load(std::memory_order_relaxed))) { stopped = true; break; }
        }
    }
    const double ms = qpc_ms(t0, qpc_now()); g_ld_spent_ms += ms; g_ld_wait_ms += ms; if (ms > g_ld_wait_max) g_ld_wait_max = ms;
    if (stopped) { g_ld_stopped++; return; }   // not a timeout: the gate's count and its off switch are untouched
    if (!jrg::loader_outcome_counts(idle, bound)) { g_ld_short++; return; }   // FIX (test16 review C1): a budget-shortened wait that ended busy is not a timeout
    if (!idle && g_ld.timeouts < 20)   // FIX (test16): the barrier's give-up is a determinism risk: said plainly
        std::fprintf(stderr, "[net] loader barrier: the file loader is still busy after %.0f ms at tick %u; the tick runs anyway (its load may land on a different tick on the other PC)\n", ms, g.done_now);
    if (g_ld.result(idle)) std::fprintf(stderr, "[net] loader boundary wait off for this match: %d timeouts in a row\n", jrg::kLoaderMissesOff);
}
void loader_end()
{
    if (!g_ld_tid) return;
    std::fprintf(stderr, "[net] loader boundary waits: %llu, mean %.3f ms, max %.1f ms, %llu timeouts%s; skipped (iteration budget used up) %llu, cut short by the budget and still busy %llu, stopped (session failed / quitting) %llu; job posted in the idle wait %llu looks, job word unreadable at the idle site %llu looks\n", (unsigned long long)g_ld.waits, g_ld.waits ? g_ld_wait_ms / (double)g_ld.waits : 0.0,
                 g_ld_wait_max, (unsigned long long)g_ld.timeouts, g_ld.off ? " (turned off)" : "", (unsigned long long)g_ld_budget_out, (unsigned long long)g_ld_short, (unsigned long long)g_ld_stopped, (unsigned long long)g_ld_posted, (unsigned long long)g_ld_word_unknown);
    g_ld_tid = 0;
}
// DIAGNOSTIC (JSP_NET_PAGE_DUMP=N, test runs only): every N session ticks of a CONFIRMED tick (a save of a final frame, hash_only), a fingerprint of every committed
// 4 KB guest page below 0x40000000 is appended to pagedump-<host|join>.bin in the run folder: u32 tick, u32 count, then count x (u32 page index, u64 hash).
// Comparing two copies' files (tools: build/bench/pagediff.py) names the first pages that stop matching, long before the checksum's parts show it.
void page_dump(uint32_t tick)
{
    static const uint32_t every = [] { char b[16] = {}; return jsp_setting_get("JSP_NET_PAGE_DUMP", b, sizeof b) ? (uint32_t)std::strtoul(b, nullptr, 10) : 0u; }();
    if (!every || g.bench || (tick - g.base) % every) return;
    static FILE* f = nullptr;
    if (!f) f = std::fopen(g.host ? "pagedump-host.bin" : "pagedump-join.bin", "wb");
    if (!f) return;
    std::vector<uint32_t> idx; std::vector<uint64_t> hs;
    for (uint64_t a = 0x10000; a < 0x40000000ull;) {
        MEMORY_BASIC_INFORMATION mi{};
        if (!VirtualQuery(vm_base + a, &mi, sizeof mi)) break;
        const uint64_t rb = (uint64_t)((uint8_t*)mi.BaseAddress - vm_base), re = rb + mi.RegionSize;
        if (mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) {
            for (uint64_t p = (rb < a ? a : rb) & ~0xFFFull; p < re && p < 0x40000000ull; p += 0x1000) {
                const uint64_t* w = (const uint64_t*)(vm_base + p); uint64_t h = 0x9E3779B97F4A7C15ull;
                for (int i = 0; i < 512; i++) h = (h ^ w[i]) * 0x100000001B3ull + (h >> 29);
                idx.push_back((uint32_t)(p >> 12)); hs.push_back(h);
            }
        }
        a = re;
    }
    const uint32_t hdr[2] = {tick - g.base, (uint32_t)idx.size()};
    std::fwrite(hdr, 4, 2, f);
    for (size_t i = 0; i < idx.size(); i++) { std::fwrite(&idx[i], 4, 1, f); std::fwrite(&hs[i], 8, 1, f); }
    std::fflush(f);
}   // FIX (hold at the boundary while no tick may run): totals for the end line
// ENHANCEMENT (testers): a match that ends on a desync or a failure writes one small text file to "reports" (JSP_NET_REPORT_DIR) that a tester can send back:
// build, settings in effect, session facts, the last 120 confirmed-tick checksums and rollbacks, the end reason. Addresses and the user's folders are removed.
jsnr::Report g_rep;
void report_start()
{
    g_rep.clear();
    char b[16]; std::snprintf(b, sizeof b, "%08x", build_id()); g_rep.set_build(b);
    for (const jpno::KV& e : jpno::kDefaults) { char v[128] = {}; if (jsp_setting_get(e.k, v, sizeof v)) g_rep.add_setting(e.k, v); }
    { char v[16] = {}; g_rep.add_setting("JSP_SHAREPAD_WATCHDOG", jsp_setting_get("JSP_SHAREPAD_WATCHDOG", v, sizeof v) && v[0] ? v : "1 (default)"); }   // FIX (rematch black screen)
    // FIX (test13): the rollback guards in effect (jsp_rb_guard.h)
    for (const char* k : {"JSP_NET_NULLCALL_GUARD", "JSP_NET_REGS_SKIP_FAIL", "JSP_NET_LOADER_WAIT"}) {
        char v[16] = {}; const bool set = jsp_setting_get(k, v, sizeof v) && v[0];
        g_rep.add_setting(k, set ? v : (!std::strcmp(k, "JSP_NET_NULLCALL_GUARD") || !std::strcmp(k, "JSP_NET_LOADER_WAIT")) ? "1 (default)" : "0 (default)");
    }
    // FIX (test14 review): the sound barrier's switches as resolved (folded into the build word: two PCs that differ are refused)
    g_rep.add_setting("sound barrier", jfi::switch_text(fs_mode(), ps3_lwcond_wake_on() != 0, cri_per_tick()));
    jsnr::SessionFacts f; f.local_slot = (int)g.plan.local_first; f.players = (int)g.plan.total_players; f.input_delay = g.bv.delay; f.base_tick = g.base;
    f.link = path_word(); g_rep.set_session(f);
    g_rep.add_machine_redactions();
}
// DIAGNOSTIC (test13, room 38: the desync tick could not name its part): every committed tick goes to the report with the 8 hash parts of that tick
// (all rng glob seed setup cam fi pad, jsp_fight_hash.cpp), when the snapshot still holds them.
std::string jsx_hex8(uint32_t v) { char b[12]; std::snprintf(b, sizeof b, "%08x", v); return b; }
void report_commit(uint32_t tick, uint32_t hash, uint32_t raw)
{
    uint64_t parts[8];
    g_rep.commit(tick - g.base, hash, raw, jsp_snapshot_ext_parts(tick, parts) ? parts : nullptr);
}
void report_write(const std::string& why)
{
    if (g.bench || !g.started_ms) return;
    g_rep.set_end_reason(why);
    char dir[400] = {};
    if (!jsp_setting_get("JSP_NET_REPORT_DIR", dir, sizeof dir) || !dir[0]) std::snprintf(dir, sizeof dir, "reports");
    CreateDirectoryA(dir, nullptr);
    std::string err; const std::string p = g_rep.write(dir, jsnr::now_local(), &err);
    if (p.empty()) std::fprintf(stderr, "[net] match report not written: %s\n", err.c_str());
    else std::fprintf(stderr, "[net] match report written: %s\n", p.c_str());
}
void log(const char* what, const std::string& s) { std::fprintf(stderr, "[net] %s%s%s\n", what, s.empty() ? "" : ": ", s.c_str()); }
std::string take_text() { std::lock_guard<std::mutex> lk(g.txt_mu); return g.fail_text; }
void set_text(const std::string& t) { std::lock_guard<std::mutex> lk(g.txt_mu); g.fail_text = t; }
// ENHANCEMENT (replays, opt-in: JSP_ROLLBACK_RECORD=1 in play_settings.txt): the session records the confirmed inputs and the checksum of every confirmed tick
// (GekkoNet's replay format). The user data names what a playback must reproduce: "JSPR", format 1, the build word (version and gameplay mods), the base tick,
// the slots, then every agreed setting of the match manifest. Saved when the match ends to JSP_ROLLBACK_RECORD_DIR, else the folder "replays" under the game's
// working folder (next to play_stderr.txt): rollback-<local date>-<time>-<build>-<host|join>.gkrp. The fight start itself (characters, stage, seed) is not in it
// yet: a playback inside the game is a later step (docs/ROLLBACK.md, replays).
std::vector<uint8_t> replay_user_data(const jpsm::Values& vals)
{
    std::vector<uint8_t> b = {'J', 'S', 'P', 'R', 1};
    auto put32 = [&](uint32_t x) { for (int i = 0; i < 4; i++) b.push_back((uint8_t)(x >> (8 * i))); };
    put32(build_id()); put32(g.done_now);
    // players, first local slot, role: 0 join, 1 host, 2 the one-machine rollback bench (no match plan: one player, slot 0)
    if (g.bench) { b.push_back(1); b.push_back(0); b.push_back(2); }
    else { b.push_back(g.plan.total_players); b.push_back(g.plan.local_first); b.push_back(g.host ? 1 : 0); }
    put32((uint32_t)vals.v.size());
    for (uint32_t x : vals.v) put32(x);
    return b;
}
// final = the match ended (logged, never written again); otherwise a periodic copy (the rollback bench writes one every 10 s, so a run that is ended by
// closing the game keeps its replay). One file per match: the name is fixed at the first write.
std::string g_replay_path;
void save_replay(bool final = true)
{
    if (!g.record || !g.started_ms) return;
    if (final) g.record = false;   // once per match
    std::vector<uint8_t> bytes;
    if (!g.sess.recording(bytes)) { if (final) log("replay", "nothing recorded"); return; }
    if (g_replay_path.empty()) {
        char dir[260] = {};
        if (!jsp_setting_get("JSP_ROLLBACK_RECORD_DIR", dir, sizeof dir) || !dir[0]) std::snprintf(dir, sizeof dir, "replays");
        CreateDirectoryA(dir, nullptr);   // fails harmlessly when it exists
        SYSTEMTIME t; GetLocalTime(&t);
        char path[400];
        std::snprintf(path, sizeof path, "%s\\%s-%04u%02u%02u-%02u%02u%02u-%08x-%s.gkrp", dir, g.bench ? "bench" : "rollback", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
                      build_id(), g.bench ? "local" : g.host ? "host" : "join");
        g_replay_path = path;
    }
    FILE* f = std::fopen(g_replay_path.c_str(), "wb");
    const bool ok = f && std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
    if (f) std::fclose(f);
    if (final || !ok) log(ok ? "replay saved" : "replay NOT saved", g_replay_path + " (" + std::to_string(bytes.size()) + " bytes)");
    if (final) g_replay_path.clear();
}

// ---- ENHANCEMENT (test14, Ranked Match: jsp_net_ranked.h, EXPERIMENTAL) ---------------------------------------------------------------------------------------------
// The native room's kind from the scene that drives the game's matching (an indirect-call observer stamps the scenes' updates), logged per room with the
// targets that ran (R1 evidence). Default: log only, every room paired as test13 (JSP_ROLLBACK_RANKED_DETECT=1 acts on it, 0 installs nothing). A link
// takes its rules (jrk::Policy) at the open and keeps them; ranked rules: no after-match menu, no re-arm, the host's single go / cancel before Start
// (pump_tick), the takeover armed at the first save after every remote connected (GameGlue::commit), score uploads refused while its session runs
// (toolkit patch 7960). Main thread except rk_icall (guest threads: relaxed atomics) and g_rk_decides / g_fight_drawn (read by the pump thread).
extern "C" int (*g_ppu_icall_hook)(uint32_t target, uint64_t* gpr);   // the runtime's indirect-call observer (patch 0500; jsp_net_native.cpp chains on it too)
extern "C" void ps3_np_score_hold(int on);                             // toolkit patch 7960: while on, sceNpScoreRecordScore[Async] is refused (dropped)
extern "C" unsigned ps3_np_score_held(void);                           // toolkit patch 7960: score uploads refused so far
struct Ranked {
    bool on = false;            // JSP_ROLLBACK_RANKED=1
    jrk::Detect detect = jrk::Detect::Off;   // JSP_ROLLBACK_RANKED_DETECT: absent = Log, 1 = Act, 0 = Off
    bool gate = true;           // JSP_ROLLBACK_SCORE_GATE not 0
    jrk::Targets tg;            // read-only once installed
    jrk::RoomKind rk;           // the kind of the native room this game is in (sticky Friendly)
    uint8_t ev_said = 0;        // the evidence bits already logged for rk.room
    bool link = false;          // the open native link has the ranked rules (lp below)
    jrk::Policy lp;             // the open link's rules, taken at its open
    bool link_open = false;     // a native link is open (for the kind-change line)
    bool held = false;          // the patch 7960 refusal is on
    bool arm_pending = false;   // ranked link: the takeover arms at the session's first save
    bool rearm_said = false;
    unsigned held_base = 0;     // ps3_np_score_held() when the refusal went on
    uint64_t off_said = 0;      // the room the "rollback off for ranked" line was logged for
    // ENHANCEMENT (test15, ranked on rollback): the confirmed tail, the end's kind and the refusal after an unconfirmed end (jsp_net_ranked.h)
    bool took_over = false;     // this match's fight was taken over (the first save armed it)
    bool tail_on = false, tail_ok = false; uint32_t tail_ko = 0; uint64_t tail_since = 0;
    jrk::AfterRefusal after; bool after_on = false;
    uint64_t full_said = 0;     // the room the "waits until the room is full" line was logged for
    uint64_t link_room = 0; int link_players = 0;   // the open ranked link's native room and its planned players (jrk::room_left)
    int gone_ok = 0;            // FIX (test15 review M4): players the match went on without (2v2 GoOn), per match: jrk::expected_players
    // FIX (test15 review M5): after an allowed ranked end, uploads held until every other PC reported its end (jrk::watch_step; native_poll)
    uint64_t watch_until = 0, watch_room = 0; uint32_t watch_match = 0; uint8_t watch_expect = 0;
    uint64_t size_said = 0;     // FIX (test15 review L6): the room the "no room size" line was logged for
    // FIX (test15 review round 2, R2-M1): the team of each rollback slot (= room record) at the session start (jrk::kTeamUnknown = not read), per match
    uint8_t slot_team[4] = { jrk::kTeamUnknown, jrk::kTeamUnknown, jrk::kTeamUnknown, jrk::kTeamUnknown };
    unsigned held_seen = 0;     // FIX (R2-L4): ps3_np_score_held() last logged with its room
    // FIX (test17, diagnostics of the seat agreement): the native room this PC is in, the one before it (a ranked pair room), how the link was planned
    uint64_t cur_room = 0, prev_room = 0; std::string plan_claim;
} g_rk;
// FIX (test15 review round 2, R2-M1): the teams of the room's records (rollback slot s = room record s), read at a ranked session's start. The room data
// R = *(0x0095839C), record r at R + 0x68 + 0x24 r, +0x16 team (0 / 1), +0x1A COM (jsp_net_native_fight.cpp jsp_native_fight_map reads the same; US 1.00
// only: the caller runs it only when jsp_native_fight_online() == 1). Anything unreadable stays kTeamUnknown (then a 3-4 player peer loss is refused).
void rk_read_teams()
{
    for (uint8_t& t : g_rk.slot_team) t = jrk::kTeamUnknown;
    const uint32_t R = vm_read32(0x0095839Cu);
    if (R < 0x10000u || R >= 0xF0000000u || (R & 3u)) return;
    for (uint32_t r = 0; r < 4; r++) {
        const uint32_t a = R + 0x68u + 0x24u * r;
        const uint8_t t = (uint8_t)vm_read8(a + 0x16u);
        if (!vm_read8(a + 0x1Au) && t <= 1) g_rk.slot_team[r] = t;
    }
}
// FIX (test15 review M5): the ranked end reports (jrk::Reports, kLinkTagRanked). Pump mutex: the pump thread receives and sends, the main thread queues and reads.
jrk::Reports g_rk_reps;
uint8_t g_rk_tx_buf[jrk::kReportLen] = {}; int g_rk_tx_left = 0; uint64_t g_rk_tx_next = 0;
// FIX (test17, Ranked 2 vs 2 on rollback, jsp_net_seat.h): the seat agreement of the current match. Pump mutex: the pump thread receives and repeats the
// seats, the main thread makes this PC's seat (seat_prepare) and decides at the session start (seat_agree).
struct SeatState {
    uint32_t match = 0; bool on = false;      // on: this match's seats are being collected (a ranked link of 3-4 players)
    bool own_ready = false; jseat::Seat own; int own_said = -1;
    jseat::Seats got; bool decided = false;
    uint8_t tx[jseat::kLen] = {}; uint64_t tx_next = 0, tx_until = 0;
};
SeatState g_seat;
void seat_reset(uint32_t match) { g_seat = SeatState(); g_seat.match = match; }   // under the pump mutex
std::atomic<bool> g_rk_agree{false};        // ENHANCEMENT (test15): the open link has the ranked rules (Policy::agree), for pump_tick (Ack flag, host decision)
std::atomic<uint64_t> g_rk_ranked_ms{0}, g_rk_friendly_ms{0};
std::atomic<uint8_t> g_rk_ev{0};            // evidence bits since the last native_poll
std::atomic<bool> g_rk_decides{false};      // the open link's host decides (Policy::host_decides), for pump_tick
std::atomic<bool> g_fight_drawn{false};     // this PC's fight HUD was drawn in the last kHudIdleFrames (boundary), for pump_tick
// FIX (test15 field, first in-game Ranked run): the client's Ack flags, read when the Ack is built (jpsm::Client::set_ack_source; pump thread, atomics).
// Was set once per pump tick after the Client's join: a Propose that came first got an Ack without kAckRanked and the host cancelled the ranked fight.
uint8_t rk_ack_flags() { return jrk::client_flags(g_fight_drawn.load(), g_rk_agree.load(), jpsm::kAckFightDrawn, jpsm::kAckRanked); }
int (*g_rk_prev_icall)(uint32_t, uint64_t*) = nullptr;
int rk_icall(uint32_t t, uint64_t* gpr)
{
    if (const uint8_t e = jrk::evidence_of(g_rk.tg, t)) {   // a 0 target never matches (NULL indirect calls)
        const uint64_t now = GetTickCount64();
        if (jrk::ev_friendly(e)) g_rk_friendly_ms.store(now, std::memory_order_relaxed);
        if (jrk::ev_ranked(e)) g_rk_ranked_ms.store(now, std::memory_order_relaxed);
        if ((g_rk_ev.load(std::memory_order_relaxed) & e) != e) g_rk_ev.fetch_or(e, std::memory_order_relaxed);
    }
    return g_rk_prev_icall ? g_rk_prev_icall(t, gpr) : 0;
}
void rk_install(bool native_on)
{
    char b[96] = {};
    g_rk.on = jsp_setting_get(jrk::kKeyRanked, b, sizeof b) && jrk::on_flag(b);
    b[0] = 0; g_rk.gate = !(jsp_setting_get(jrk::kKeyScoreGate, b, sizeof b) && jrk::off_flag(b));
    // FIX (test15): JSP_ROLLBACK_RANKED=1 alone turns ranked on (detection acts unless JSP_ROLLBACK_RANKED_DETECT says otherwise): one off switch
    b[0] = 0; const bool dh = jsp_setting_get(jrk::kKeyDetect, b, sizeof b); const jrk::Detect d = jrk::detect_for(g_rk.on, dh ? b : nullptr);
    b[0] = 0;
    if (jsp_setting_get(jrk::kKeyTargets, b, sizeof b) && b[0] && !jrk::parse_targets(b, &g_rk.tg))
        std::fprintf(stderr, "[net] ranked: %s='%s' not understood (\"r1,r2;f1,f2\", hex, nonzero): the default scene targets stay\n", jrk::kKeyTargets, b);
    if (native_on && d != jrk::Detect::Off) { g_rk_prev_icall = g_ppu_icall_hook; g_ppu_icall_hook = rk_icall; g_rk.detect = d; }
    std::fprintf(stderr, "[net] ranked: room kind detection %s (scene targets ranked %X %X, friendly %X %X); rollback in Ranked Match %s; score uploads on a ranked link %s\n",
                 jrk::detect_text(g_rk.detect), g_rk.tg.ranked[0], g_rk.tg.ranked[1], g_rk.tg.friendly[0], g_rk.tg.friendly[1],
                 g_rk.on && g_rk.detect == jrk::Detect::Act ? "ON (JSP_ROLLBACK_RANKED=1, EXPERIMENTAL)" : g_rk.on ? "off (JSP_ROLLBACK_RANKED_DETECT=0 keeps it off)" : "off",
                 g_rk.gate ? "refused while its session runs (patch 7960)" : "not refused (JSP_ROLLBACK_SCORE_GATE=0)");
}
// The kind of the room the game is in now (0 = none), as detected (the caller applies jrk::effective). Logged per room: each new kind and each new
// evidence target (TODO-MAPPING R1); a change never closes a link (jrk::on_kind_change).
jrk::Kind rk_see(uint64_t room)
{
    if (g_rk.detect == jrk::Detect::Off) return jrk::Kind::Unknown;
    const uint64_t rm = g_rk_ranked_ms.load(std::memory_order_relaxed), fm = g_rk_friendly_ms.load(std::memory_order_relaxed);
    const uint8_t ev = g_rk_ev.exchange(0, std::memory_order_relaxed);
    const uint64_t now = GetTickCount64();   // FIX (review 6): after the loads, so a stamp is never newer than `now` by a race (jrk::fresh also takes it as age 0)
    const uint64_t prev_room = g_rk.rk.room;
    const jrk::Kind before = prev_room == room ? g_rk.rk.kind : jrk::Kind::Unknown;
    const bool changed = g_rk.rk.see(room, jrk::kind_now(now, rm, fm), room ? ev : 0);
    if (prev_room != room) g_rk.ev_said = 0;
    if (room && (changed || (g_rk.rk.ev & ~g_rk.ev_said))) {
        g_rk.ev_said = g_rk.rk.ev;
        const uint8_t e = g_rk.rk.ev;
        const std::string was = changed && before != jrk::Kind::Unknown ? std::string(" (was ") + jrk::kind_text(before) + ")" : std::string();
        const std::string ra = rm ? std::to_string(now >= rm ? now - rm : 0) + " ms ago" : std::string("never");
        const std::string fa = fm ? std::to_string(now >= fm ? now - fm : 0) + " ms ago" : std::string("never");
        std::fprintf(stderr, "[net] ranked: native room %llu: kind %s%s; scene targets seen in this room:%s%s%s%s%s (ranked scene %s, friendly scene %s)%s\n",
                     (unsigned long long)room, jrk::kind_text(g_rk.rk.kind), was.c_str(),
                     e & jrk::kEvF0 ? " 292090" : "", e & jrk::kEvF1 ? " 2915C8" : "", e & jrk::kEvR0 ? " 2A95B8" : "", e & jrk::kEvR1 ? " 2A8B70" : "", e ? "" : " none",
                     ra.c_str(), fa.c_str(), g_rk.detect == jrk::Detect::Act ? "" : " [log only: paired as before]");
        if (changed && before != jrk::Kind::Unknown && jrk::on_kind_change(before, g_rk.rk.kind) == jrk::Reaction::LogOnly && g_rk.link_open)
            std::fprintf(stderr, "[net] ranked: the room's kind changed while its rollback link is open: the link keeps the rules it opened with\n");
    }
    return room ? g_rk.rk.kind : jrk::Kind::Unknown;
}
// toolkit patch 7960: score uploads refused exactly while a ranked link's session runs (jrk::refuse_uploads); idempotent, one line per change.
extern "C" int ps3_np_matching2_room(uint64_t* room, int* members, int* max, int* is_owner, char* peer, int peer_n);   // toolkit patch 7924; any thread
// FIX (test15 review round 2, R2-L4): the native room this PC is in now (0 = none), for the score-upload lines (the game's RecordScore must come from the
// room the ranked fight was played in: AfterRefusal ends in another room)
uint64_t rk_room_now()
{
    uint64_t rn = 0; int mem = 0, mx = 0, own = 0;
    return ps3_np_matching2_room(&rn, &mem, &mx, &own, nullptr, 0) == 2 ? rn : 0;
}
void rk_hold(bool running)
{
    // ENHANCEMENT (test15): or after an unconfirmed ranked end, for that room (jrk::AfterRefusal; native_poll ends it)
    // FIX (test15 review M5): or while an allowed ranked end waits for the other PCs' end reports (g_rk.watch_until, at most jrk::kWatchMs)
    const bool want = jrk::refuse_uploads(g_rk.link ? g_rk.lp : jrk::Policy(), running) || g_rk.after_on || g_rk.watch_until != 0;
    if (want == g_rk.held) return;
    g_rk.held = want;
    if (want) g_rk.held_base = ps3_np_score_held();
    ps3_np_score_hold(want ? 1 : 0);
    const unsigned long long rm = rk_room_now();   // FIX (R2-L4): every line names the room
    if (want && g_rk.watch_until && !g_rk.after_on) std::fprintf(stderr, "[net] ranked: score uploads held until the other PC(s) report their end of the match (patch 7960 drops them) [room %llu]\n", rm);
    else if (want && g_rk.after_on) std::fprintf(stderr, "[net] ranked: score uploads refused for this room (the ranked fight did not end on a confirmed result; patch 7960 drops them) [room %llu]\n", rm);
    else if (want) std::fprintf(stderr, "[net] ranked: score uploads refused while this ranked session runs (patch 7960: a request in it is dropped, never sent later) [room %llu]\n", rm);
    else std::fprintf(stderr, "[net] ranked: score uploads allowed again; refused during the session: %u [room %llu: a RecordScore from now on is sent]\n", ps3_np_score_held() - g_rk.held_base, rm);
}

// ENHANCEMENT (lobby): the per-match state back to what a fresh process has, so another session can start in this process (a second jsp_net_lobby_open, or a
// rematch later). Main thread; the audio / clock / sound-server locks are already ended (end_with runs their end functions first). The GekkoNet session itself
// is stopped separately (kLingerMs, boundary / conn_close / the next start), so the other PC can still confirm the last ticks.
extern "C" int ps3_np_matching2_room(uint64_t* room, int* members, int* max, int* is_owner, char* peer, int peer_n);   // toolkit patch 7924; any thread
void reset_match()
{
    g.glue.reset();   // holds references to sess and stepper; a new one is made at the next start
    g.base = 0; g.fight_seen = false; g.hud_mark = g.hud_tick = 0; g.hud_seen = 0; g.hud_seen_set = false;
    g.skip_sim = g.skip_pad = g.was_replaying = false; g.cancel_since = 0;
    g.last_run_ms = g.started_ms = 0; g.settings_shown_ms = 0;   // started_ms = 0: the presence no longer counts a match
    g.bv = jpnb::Values(); g.badge_every = jpnb::Every(); g.status_every = jpnb::Every(); g.ping_every = jpnb::Every();
    g.record = false; g.match_winner = 0; ko_clear();
    g_ad = jpdr::State();   // ENHANCEMENT (adaptive input delay): per match (the rematch carry was kept by end_with before this)
    g_ts_peak_us = 0; g_ts_peak_ms = 0;   // FIX (depth trigger vs a slow peer): per match
    g_perf = jpperf::Match();   // ENHANCEMENT (match perf summary): per match
    g_hz = jph::Match(); g_hz_exit = 0; g_hz_after_rerun = false;   // DIAGNOSTIC (per-hitch line): per match
    g_audio_waits = g_audio_timeouts = 0; g_audio_wait_ms = 0;
    g_hold_ms = 0; g_holds = g_hold_renders = 0;
    g_regs_saved = g_regs_restored = g_regs_skipped = 0; g_regs_skip_lines = 0; g_regs_hold_fail = g_regs_raced = 0;
    if (g_regs) for (int i = 0; i < kRegRing; i++) { g_regs[i].tick = 0xFFFFFFFFu; g_regs[i].mask = 0; }   // tick numbers repeat in the next fight
    g_ko_track = 0;   // the offline game as before (set again by start_session)
    rk_hold(false); g_rk.arm_pending = false;   // ENHANCEMENT (test14): no session runs: score uploads go through again (patch 7960), no takeover waits
    g_rk.took_over = g_rk.tail_on = g_rk.tail_ok = false; g_rk.tail_ko = 0; g_rk.tail_since = 0;   // ENHANCEMENT (test15): per match
    g_rk.gone_ok = 0;   // FIX (test15 review M4): per match
    for (uint8_t& t : g_rk.slot_team) t = jrk::kTeamUnknown;   // FIX (test15 review round 2, R2-M1): per match (read at the session start)
    // ENHANCEMENT (native fight takeover): the game's own online fight code runs as before (arm(0) is a no-op when not armed). DECISION (changed by the native
    // fight fix): the disarm restores share pad +0x6D8 and +0x6DC to what they held when armed, when the share pad object is still the same one (a new object
    // is left alone). The fix chose this over calling 0x454EE8 from the main thread. Unverified in a game run.
    jsp_native_fight_arm(0);
    jsp_fight_hash_native_online(0);   // FIX (review of PR 248): offline fights (and the bench) keep the battle setup table in the checksum
    // The fight that ended is forgotten: the next fight anchors again from done = 0 (without this a second fight never anchors and done stays where it was),
    // so a re-armed session waits for the NEW fight's anchor (ts.done >= 1) and its first HUD draw (hud_seen above).
    jsp_fight_hash_reset_fight();
}

// The match is over (session failure, Cancel, disconnect, End match): the local settings come back (handshake end_match / match_ended), the pad hook goes, the fight runs on locally.
// ENHANCEMENT (lobby): the link (socket, rendezvous, handshake objects, pump thread) stays open and the per-match state is reset (reset_match), so a new
// session can start in this process; the GekkoNet session lingers kLingerMs (boundary stops it).
void end_with(const std::string& text, bool quiet = false)
{
    if (text != "Match ended" && text.rfind("Match over", 0) != 0) report_write(text);   // ENHANCEMENT (testers): a desync / failure / disconnect leaves a report to send (not a normal end)
    audio_lock_end();
    jsp_stepper_lockstep(0);
    cri_lock_end();
    guest_clock_end();
    nullcall_end();   // FIX (test13)
    loader_end();     // STRUCTURAL (test13): its end line (only when it ran)
    save_replay();   // before the stepper is torn down; the session object still holds the recording after a failure
    if (g_ghost_net) { jsp_ghost_net_end(); g_ghost_net = false; }   // ENHANCEMENT (ghost, online): unconfirmed rows are discarded
    if (g.glue) std::fprintf(stderr, "[net] saves %llu, of which without a snapshot (final frame) %llu\n", (unsigned long long)g.glue->commits(), (unsigned long long)g.glue->skipped());
    // DIAGNOSTIC (test12, rollback cost): the re-run saves of rollbacks apart (the ones a replay pays), and the snapshots of exactly the final frame
    if (g.glue) std::fprintf(stderr, "[net] re-run saves %llu, of which without a snapshot %llu; snapshots of exactly the final frame %llu (a Load can still target it)\n",
                             (unsigned long long)g.glue->rerun_commits(), (unsigned long long)g.glue->rerun_skipped(), (unsigned long long)g.glue->at_final());
    if (g.glue) std::fputs(g.glue->arrival_summary().c_str(), stderr);   // DIAGNOSTIC (test10, snap-poll): how fast predicted frames became final
    if (g.bench && g.started_ms) bench_line("total", g.bs_total, (double)(GetTickCount64() - g.started_ms) / 1000.0);
    jsp_snapshot_ext_set_idle_hook(nullptr);   // the gate must not call into a finished session
    jsp_snapshot_ext_guard_summary();
    if (g.started_ms) log_status();   // the session ran: its last status line
    perf_log();   // ENHANCEMENT (match perf summary): the five [perf] summary lines of this match and the hitch-cause line (jsp_hitch.h)
    badge(""); ping_hide();
    set_text(text); g.phase = Phase::Ended; g.skip_sim = g.skip_pad = false;
    if (g.was_replaying || g.stepper.replaying()) jsp_stepper_replay(0, g.done_now);   // an end during a replay: gate, clock and flag off
    g.was_replaying = false;
    jsp_stepper_abort();
    jsp_stepper_net_disable();
    jsp_snapshot_ext_session_end();   // FIX (same-link rematch, run native-rm1): the snapshot ring of this session goes; the next match baselines afresh at its tick 1
    // FIX (rematch black screen) + ENHANCEMENT (post-game / pick): ONE test of a normal end (an agreed KO / time-up hand-back, "Match over..."). The watchdog's flag
    // is set BEFORE the disarm below (the disarm consumes it and opens the watchdog's scope); the pick prompt opens AFTER the disarm, on the same test,
    // so every match whose prompt opens also has the watchdog armed for the native exit that runs under the prompt.
    const jspo::End er = jspo::end_rule(text);   // FIX (pick7): jkr::normal_end (jsp_net_ko_rule.h) for the flag, the prompt and the re-arm alike
    if (er.wd_flag) jsp_native_fight_end_normal();
    jsp_native_fight_arm(0);   // ENHANCEMENT (native fight takeover): after the last tick (reset_match below does it again; a no-op when not armed)
    { std::lock_guard<std::mutex> lk(g.pump.mutex()); if (g.host && g.mh) g.mh->end_match(); else if (!g.host && g.mc) g.mc->match_ended(); }
    log("ended", text);
    if (g_rk.link && g.started_ms) {   // ENHANCEMENT (test15): what the game may upload after this ranked match (jrk::end_kind; user rule: confirmed
        // state only, and the win for the player whose opponent quit or dropped before the KO)
        uint64_t rn = 0; int mem = 0, mx = 0, own = 0;
        const int rst = ps3_np_matching2_room(&rn, &mem, &mx, &own, nullptr, 0);
        // FIX (test15 review M4): against the players still expected (a 2v2 leaver the match went on without is not counted again)
        const int expect_n = jrk::expected_players(g_rk.link_players, g_rk.gone_ok);
        const bool left = jrk::room_left(rst, rn, mem, g_rk.link_room, expect_n);
        // FIX (test15 review M2): "Left the lobby" after native_poll closed the link because the OTHER player left the room is a peer loss
        const jrk::EndCause cause = jrk::end_cause_room(jrk::end_cause(text.c_str()), text.c_str(), left || g_close_peer_left.load());
        // FIX (test15 review round 2): which PCs are gone (GekkoNet's gone slots, their owners), whether they all reported "Quit" for this match (R2-H1: F9 /
        // the menus' end / leaving there before the KO = the opponent quit), and whether every gone player is on the other team (R2-M1: 2v2)
        const uint8_t gone_slots = g.sess.stats().gone_mask;
        uint8_t owner[4] = { 0xFF, 0xFF, 0xFF, 0xFF }, remotes = 0, quit_have = 0;
        { std::lock_guard<std::mutex> lk(g.pump.mutex());
          for (const PeerSlots& r : g.plan.remotes) {
              if (r.peer >= 8) continue;
              remotes |= (uint8_t)(1u << r.peer);
              for (unsigned s = r.first_slot; s < (unsigned)r.first_slot + r.count && s < 4; s++) owner[s] = r.peer;
          }
          quit_have = g_rk_reps.quit_of(g.match_k); }
        const uint8_t local_slots = g.plan.local_count ? (uint8_t)(((1u << g.plan.local_count) - 1u) << g.plan.local_first) : 0;
        const uint8_t quit_need = jrk::quit_needed(gone_slots, owner, remotes);
        const bool other_team = jrk::gone_other_team(g_rk.link_players, gone_slots, local_slots, g_rk.slot_team);
        // FIX (test15 review M3): after a confirmed KO (match_winner) a quit or a peer loss keeps the decided result
        const jrk::EndKind k = jrk::end_kind(cause, g_rk.tail_ok, g_rk.took_over, left, g.match_winner > 0, jrk::quit_by(quit_need, quit_have), other_team);
        std::fprintf(stderr, "[net] ranked: match %u ended: %s (room %llu now %d member(s), the link had %d, %d still expected; gone slots %X, teams %d %d %d %d, quit reports %02X of %02X): %s\n",
                     g.match_k, jrk::end_cause_text(cause), (unsigned long long)(rst == 2 ? rn : 0), rst == 2 ? mem : 0, g_rk.link_players, expect_n, (unsigned)gone_slots,
                     g_rk.slot_team[0] > 1 ? -1 : (int)g_rk.slot_team[0], g_rk.slot_team[1] > 1 ? -1 : (int)g_rk.slot_team[1], g_rk.slot_team[2] > 1 ? -1 : (int)g_rk.slot_team[2],
                     g_rk.slot_team[3] > 1 ? -1 : (int)g_rk.slot_team[3], (unsigned)quit_have, (unsigned)quit_need, jrk::end_kind_text(k));
        if (k == jrk::EndKind::OpponentQuit && !left)
            std::fprintf(stderr, "[net] ranked: match %u: the other PC(s) reported they quit before the KO: the opponent quit: score uploads allowed\n", g.match_k);
        const uint64_t tnow = GetTickCount64();
        if (jrk::refuse_after(g_rk.lp, k)) {
            g_rk.after.start(g_rk.link_room, tnow, k == jrk::EndKind::PeerLossWait ? expect_n : 0, quit_need, g.match_k); g_rk.after_on = true;
            // FIX (test15 review H1): no time limit while in that room
            std::fprintf(stderr, "[net] ranked: the game's score uploads stay refused while this PC is in room %llu (no time limit), or for %u s in no room%s\n", (unsigned long long)g_rk.link_room,
                         (unsigned)(jrk::kNoRoomMs / 1000), k == jrk::EndKind::PeerLossWait ? "; allowed at once if, within 30 s, the room shows the other player gone or the other PC reports it quit" : "");
        } else if (jrk::watch_after(g_rk.lp, k)) {   // FIX (test15 review M5): held until every other PC still in the match reported a clean end
            const uint8_t gone = g.sess.stats().gone_mask;
            uint8_t expect = 0;
            { std::lock_guard<std::mutex> lk(g.pump.mutex());
              for (const PeerSlots& r : g.plan.remotes) {
                  const uint8_t slots = r.count ? (uint8_t)(((1u << r.count) - 1u) << r.first_slot) : 0;
                  if (slots & (uint8_t)~gone && r.peer < 8) expect |= (uint8_t)(1u << r.peer);
              } }
            g_rk.watch_until = tnow + jrk::kWatchMs; g_rk.watch_room = g_rk.link_room; g_rk.watch_match = g.match_k; g_rk.watch_expect = expect;
            std::fprintf(stderr, "[net] ranked: score uploads held until the other PC(s) report their end (peers %02X, at most %u s): a desync found there after this end refuses them\n",
                         (unsigned)expect, (unsigned)(jrk::kWatchMs / 1000));
        }
        {   // FIX (test15 review M5): this PC's own end, to every other PC (repeated by the pump thread)
            std::lock_guard<std::mutex> lk(g.pump.mutex());
            if (g.plan_ready) {
                jrk::encode_report(jspnet::kLinkTagRanked, g.plan.session_id, g.match_k, jrk::report_of(k), g_rk_tx_buf);
                g_rk_tx_left = jrk::kReportTx; g_rk_tx_next = 0;
            }
        }
    }
    rk_hold(false);   // ENHANCEMENT (test14): the session's last tick is behind us: the game's own result scene may upload its (confirmed) result
    if (g.started_ms) std::fprintf(stderr, "[net] score uploads refused by patch 7960 in this process: %u (refused = dropped, never sent later)\n", ps3_np_score_held());
    if (er.prompt && g_rk.link && !g_rk.lp.after_menu) {   // ENHANCEMENT (test14, Ranked Match): no Fight again / Select character there: the game's own ranked flow continues
        std::lock_guard<std::mutex> lk(g.pump.mutex());
        if (g.flow.is_open()) g.flow.decline((uint16_t)g.match_k);
        std::fprintf(stderr, "[net] ranked: match %u ended normally: no after-match menu in Ranked Match, the game's own ranked flow continues\n", g.match_k);
    } else if (er.prompt) {   // ENHANCEMENT (post-game / pick): a normal end of a native-room link opens the prompt (seq = this match, the same on every PC)
        std::lock_guard<std::mutex> lk(g.pump.mutex());
        // FIX (pick7): only when every PC has JSP_ROLLBACK_PICK=1 (the switch handshake, jsp_net_pick_flow.h 1b); else both PCs behave as off
        if (g.flow.is_open()) {
            if (g.flow.match_end((uint16_t)g.match_k, now_ms())) std::fprintf(stderr, "[net] postgame: prompt open (match %u, %d players)\n", g.match_k, g.flow.players());
            else if (g.flow.players() == 2) std::fprintf(stderr, "[net] postgame: off for match %u on both PCs: %s\n", g.match_k, g.flow.decline_why() == 2 ? "the other PC did not open its menu for this match"
                              : "the other PC has not confirmed JSP_ROLLBACK_PICK=1 (every PC needs it)");
            else std::fprintf(stderr, "[net] postgame: off for match %u on every PC: %s\n", g.match_k, g.flow.decline_why() == 2 ? "another PC did not open its menu for this match"   // ENHANCEMENT (test13): 3-4 players
                              : "another PC has not confirmed JSP_ROLLBACK_PICK=1 and JSP_ROLLBACK_PICK_MULTI=1 (every PC needs both)");
        }
    } else if (g.started_ms) {   // FIX (test13 integration review 1): an abnormal end of a match that ran: the other PCs' prompts for it close at once (Flow::decline)
        std::lock_guard<std::mutex> lk(g.pump.mutex());
        if (g.flow.is_open()) {
            g.flow.decline((uint16_t)g.match_k);
            std::fprintf(stderr, "[net] postgame: match %u did not end normally here: no after-match menu for it, the other PC%s told at once\n", g.match_k,
                         g.flow.players() > 2 ? "s are" : " is");
        }
    }
    if (quiet) set_text(""); else show(text);   // quiet: the rendezvous texts are on the main menu's notice (jsp_net_notice); the message line stays empty so it does not clear that layer
    g.ended_ms = GetTickCount64();   // ENHANCEMENT (lobby): the session is stopped kLingerMs from now (boundary)
    // ENHANCEMENT (same-link rematch): a match that ran ended inside its fight; a re-armed match waits until that fight is gone (boundary, fresh_gate)
    g.last_end_ok = er.last_end_ok;
    if (g.started_ms) g.fresh_gate = true;
    // ENHANCEMENT (rematch carry): what this match settled on, for the next session on this link (a match that did not run keeps what was there)
    if (g.started_ms && !g.bench && g_ad_on > 0 && g_ad_carry_on) jpdr::carry_keep(g_ad_carry, link_key(), g_ad, g_ad_man_delay);
    reset_match();
}
// After a local failure the peer is told WHY by a handshake Cancel (Gekko's disconnect alone would show it only 'Opponent disconnected'). The peer waits a moment for it.
void send_failure_cancel()
{
    std::lock_guard<std::mutex> lk(g.pump.mutex());
    if (g.host && g.mh) g.mh->cancel(jpsm::Reason::SessionFailed); else if (!g.host && g.mc) g.mc->abort(jpsm::Reason::SessionFailed);
}
bool m2_cancelled_within(int ms, std::string* text)
{
    for (int waited = 0;; waited += 20) {
        { std::lock_guard<std::mutex> lk(g.pump.mutex());
          if (g.plan_ready) {
              const jpsm::State st = g.host ? g.mh->state() : g.mc->state();
              if (jpsm::terminal(st) && st != jpsm::State::Ended) { *text = std::string("match cancelled: ") + jpsm::explain(g.host ? g.mh->reason() : g.mc->reason()); return true; }
          } }
        if (waited >= ms) return false;
        Sleep(20);
    }
}
extern "C" int jsp_mods_copy_mismatch(void);   // jsp_mods.cpp: 1 = a gameplay archive copy opened after start differs from the planned copy
void pump_fail(const std::string& t);
// True (and the session ends with the start-up refusal's text) when the mod set no longer runs as listed. Pump thread only.
bool mods_refuse_now()
{
    const char* why = jmods::rollback_gate(jsp_mods_copy_mismatch() != 0);
    if (!why) return false;
    std::fprintf(stderr, "[net] rollback refused: %s: off\n", why);
    pump_fail(std::string("rollback refused: ") + why);
    return true;
}
void pump_fail(const std::string& t, bool quiet)
{
    log("settings layer / rendezvous ended", t);
    if (!quiet && g.rrz && !g.plan_ready) g_rdv.ended();   // ended before the games met by another path (a mods refusal, the startup-evidence wait): no "waiting" band is left behind
    { std::lock_guard<std::mutex> lk(g.txt_mu); if (!g.m2_ended.load()) { g.m2_text = t; g.m2_quiet = quiet; } }
    g.m2_ended = true;   // the main thread acts on it (boundary)
}
void pump_fail(const std::string& t) { pump_fail(t, false); }

uint64_t random_session_id()
{
    uint64_t r = 0;
    try { std::random_device rd; r = ((uint64_t)rd() << 32) | rd(); } catch (...) {}
    r ^= now_ms() * 0x9e3779b97f4a7c15ull;
    return r ? r : 1;
}

// ENHANCEMENT (test13): one menu message to every peer of the menu (jspm4::menu_seats: 2 players = the one remote, host ? 1 : 0, as before). Pump mutex held.
void menu_send(const uint8_t* b, size_t n) { for (int i = 0; i < g.menu_nto; i++) g.link->send(g.menu_to[i], b, n); }

// ---- the pump thread: rendezvous, handshake objects, handshake driving (everything under the pump mutex) ----------------------------------------------------------
// FIX (review M2): a peer's player number for the cheat text at the host (its first game slot + 1), only in a plan of more than 2 players (0 = "the
// other player"). The plan's slots are the rollback session's; the room shows its members in its own order, so the text says "Player N" plainly.
int plan_player_of(uint8_t peer)
{
    if (g.plan.total_players <= 2) return 0;
    for (const PeerSlots& r : g.plan.remotes) if (r.peer == peer) return (int)r.first_slot + 1;
    return 0;
}
void pump_tick(uint64_t t)
{
    // FIX (test15 review M5): the ranked end report (end_with queued it), before the ended-match return below
    if (g_rk_tx_left > 0 && g.link && g.plan_ready && t >= g_rk_tx_next) {
        g_rk_tx_left--; g_rk_tx_next = t + 100;
        for (const PeerSlots& r : g.plan.remotes) g.link->send(r.peer, g_rk_tx_buf, jrk::kReportLen);
    }
    // FIX (test17, Ranked 2 vs 2): this PC's seat to every other PC, repeated (datagrams; a slower PC may still be loading), for this match only
    if (g_seat.own_ready && g_seat.match == g.match_k && g.link && g.plan_ready && t >= g_seat.tx_next && t < g_seat.tx_until) {
        g_seat.tx_next = t + jseat::kTxEveryMs;
        for (const PeerSlots& r : g.plan.remotes) g.link->send(r.peer, g_seat.tx, jseat::kLen);
    }
    // ENHANCEMENT (test14, online 1 vs 1): before the ended-match return below (the room between matches is where the next build happens)
    if (g.phase.load() != Phase::Off && g.link && g_one.is_open() && !g.plan.remotes.empty()) {
        const uint8_t to = g.plan.remotes[0].peer;
        // FIX (review 2, 4): nothing of the agreement is sent while a rollback match runs (a pending ack or offer goes once it is over)
        const bool quiet = g.phase.load() == Phase::Running;
        jsp1::Msg m;
        if (!quiet && g_one.take(t, &m)) { uint8_t b[1 + jsp1::kMsgLen]; b[0] = jsp1::kTag; jsp1::encode(m, b + 1); g.link->send(to, b, sizeof b); }
        // FIX (review 1, the required check): every build on this link is reported, labelled with the link's match number (FIX review 2, 2: a build
        // before the next match is armed is relabelled there, match_arm)
        unsigned seq = 0; const int bm = jsp_native_1v1_built(&seq);
        if (seq != g_one_seq) {
            g_one_seq = seq; g_one.set_built(g.match_k, (jsp1::Mode)bm, t);
            std::fprintf(stderr, "[net] 1v1: built %s for match %u (reported to the other PC until the session start)\n", jsp1::mode_text((jsp1::Mode)bm), (unsigned)g.match_k);
        }
        jsp1::Report rp;
        if (!quiet && g_one.take_report(t, &rp)) { uint8_t b[1 + jsp1::kReportLen]; b[0] = jsp1::kTag; jsp1::encode_report(rp, b + 1); g.link->send(to, b, sizeof b); }
        one_mirror(t);
        const int a = (int)g_one.applied(t);
        if (a != g_one_said) { g_one_said = a; std::fprintf(stderr, "[net] 1v1: a fight started now on this link would be %s on this PC\n", jsp1::mode_text((jsp1::Mode)a)); }
    }
    // ENHANCEMENT (post-game / pick): before the ended-match return below (the prompt runs after the match); 2 players: the one remote, peer 1 from the host,
    // peer 0 from the client. ENHANCEMENT (test13, JSP_ROLLBACK_PICK_MULTI=1): 3-4 players: every remote peer of the plan (menu_send)
    if (g.phase.load() != Phase::Off && g.link && g.flow.is_open()) {
        if (g.phase.load() == Phase::Running) g.flow.fight_running();
        // FIX (pick7, the freeze owner while the menu is up): every new flip proves the game runs; with the menu up and none for 60 s this
        // thread leaves the menu for this PC (jsp_net_pick_flow.h 3), as it ends a running match on the frame clock's failure below
        { static uint32_t last_flip = 0; const uint32_t f = cellGcm_flip_request_count(); if (f != last_flip) { last_flip = f; g.flow.game_alive(t); } }
        g.flow.pump(t, menu_send);
        if (g.flow.take_froze())
            std::fprintf(stderr, "[net] postgame: the game made no flip for %llu s with the after-match menu up: the pump thread leaves it for this PC (the other PC is told now)\n",
                         (unsigned long long)(jspf::kFreezeMs / 1000));
    }
    if (g.phase.load() == Phase::Off || g.m2_ended.load()) return;   // once ended nothing more is logged or driven (no 10 lines a second after a refusal)
    // FIX (review of the upstream merge, finding 2): the keepalive worker ended the session on the frame clock's failure (jsp_host_abort.h) but only
    // disconnected; tell the peer why at once (handshake Cancel, SessionFailed), as the old pump watchdog did. This tick runs under the pump mutex
    // (M2Pump), so the handshake objects are called directly, not through the main thread's helper (which takes that mutex).
    if (jsr::stall_cancel_due(g.phase.load() == Phase::Running, g.bench != 0, g.sess.failed(), jsp_stepper_lockstep_failed() != 0, g.stall_told.load()) &&
        g.plan_ready && !g.stall_told.exchange(true)) {
        std::fprintf(stderr, "[net] the frame clock failed and the session ended on it: the pump thread tells the other PC (handshake Cancel)\n");
        if (g.host && g.mh) g.mh->cancel(jpsm::Reason::SessionFailed); else if (!g.host && g.mc) g.mc->abort(jpsm::Reason::SessionFailed);
    }
    if (g.rp) g.rp->pump();   // re-psn: from the very first tick, BEFORE the startup-evidence wait (up to 240 s): the server drops a client that does not poll for 90 s (heartbeat inside psnr_poll); this thread is the only one that calls the psnr client
    if (!g.evidence_ready.load()) {   // the handshake belongs after boot: Startup-field evidence (renderer pipe state, installed render60 mode) must exist when a proposal is checked
        uint64_t& first = g.ev_first; uint64_t& next = g.ev_next;   // per connection (conn_close resets them)
        if (!first) first = t;
        if (!jpss::reader_startup().available) {
            if (t >= next) { next = t + 5000; std::fprintf(stderr, "[net] waiting for startup evidence (render60 mode=%d, pipe state=%d, %llu s)\n", render60_mode(), rsx_d3d12_pipe_effective_state(), (unsigned long long)((t - first) / 1000)); }
            // Cases where it can never arrive: another render60 mode is installed (no canonical choice), or the renderer's pipe witness stays unavailable past a generous bound.
            if (render60_mode() != 0) pump_fail(std::string(jpsm::explain(jpsm::Reason::NoStartupEvidence)) + " (render60 mode is on: rollback needs it off)");
            else if (t - first > 240000) pump_fail(std::string(jpsm::explain(jpsm::Reason::NoStartupEvidence)) + " (the renderer pipe state never became available)");
            return;
        }
        g.evidence_ready = true; log("startup evidence available", "starting the rendezvous");
    }
    g.hub->pump();   // channels keep retransmitting / acknowledging after the plan too
    {   // one line every 5 s: where a failed run stopped
        uint64_t& next = g.wait_next;
        if (t >= next) {
            next = t + (g.phase.load() == Phase::Running ? 30000 : 5000);   // dense before the session starts, sparse after
            std::fprintf(stderr, "[net] waiting: phase=%d plan=%d m2=%d m2_started=%d m2_ended=%d sent=%llu recv=%llu dropped=%llu unknown_tag=%llu send_fail=%llu (err %d) hub_ignored=%llu rz_rejected=%llu\n",
                         (int)g.phase.load(), (int)g.plan_ready, g.plan_ready ? (int)(g.host ? g.mh->state() : g.mc->state()) : -1, (int)g.m2_started.load(), (int)g.m2_ended.load(),
                         (unsigned long long)g.mux.sent, (unsigned long long)g.mux.received, (unsigned long long)g.mux.dropped, (unsigned long long)g.mux.unknown_tag,
                         (unsigned long long)g.mux.send_fail, g.mux.last_send_err, (unsigned long long)g.hub->ignored, (unsigned long long)rz_rejected());
        }
    }
    if (g.m2_ended.load()) return;
    {   // every state change of the handshake, both roles
        int& last = g.hs_last;
        const int cur = g.plan_ready ? (int)(g.host ? g.mh->state() : g.mc->state()) : -1;
        if (cur != last) { last = cur; std::fprintf(stderr, "[net] handshake state -> %d (%s)\n", cur, g.host ? "host" : "client"); }
    }
    if (!g.plan_ready) {
        // ENHANCEMENT (mods, D40): a gameplay archive copy that was first opened after start and differs (jsp_mods.cpp) means this process
        // no longer runs the set its build word names: no rendezvous and no Hello from then on. A session already past its Hello is not ended here.
        if (mods_refuse_now()) return;
        const int r = g.rz->poll();
        if (r < 0) {
            if (g.rrz && g.rrz->version_mismatch()) {   // ENHANCEMENT (version mismatch message): on the message line too (the Friendly Match room shows no main menu notice); then the menu notice
                std::fprintf(stderr, "[net] rendezvous failed: %s\n", g.rz->error().c_str());
                pump_fail(g.rrz->notice1(), false); g_rdv.failed(g.rrz->notice1(), g.rrz->notice2());
            }
            else if (g.rrz && !g.rrz->notice1().empty()) { g_rdv.failed(g.rrz->notice1(), g.rrz->notice2()); pump_fail("rendezvous failed: " + g.rz->error(), true); }   // on the menu notice
            else pump_fail("rendezvous failed: " + g.rz->error());
            return;
        }
        if (r == 0) return;
        if (g.rrz) g_rdv.met();   // met: the waiting notice goes
        g.plan = g.rz->plan();
        // ENHANCEMENT (4-player online): every remote by its peer id (host 0, clients 1..; with 2 peers: the one remote at host ? 1 : 0, as before)
        for (const PeerSlots& r : g.plan.remotes) g.link->set_peer(r.peer, r.ep);
        if (mods_refuse_now()) return;   // the same check right before the Hello (begin / join send it)
        if (g.host) {
            g.mh.reset(new jpsm::Host(*g.link, g.ev, g.caps, 0));
            if (g.mh->begin(g.plan.session_id, g.plan.roster_mask(), g.plan.session_id ^ 0x5eedull, t) != jpsm::Reason::None) { pump_fail("settings handshake: cannot begin"); return; }   // roster 0b11 for 2 peers
        } else {
            g.mc.reset(new jpsm::Client(*g.link, g.ev, g.caps, g.plan.local_peer));   // 1 for 2 peers
            g.mc->set_ack_source(rk_ack_flags);   // FIX (test15 field): before the Hello: the host's Propose can arrive before the next pump tick
            if (g.mc->join(g.plan.session_id, 0, t) != jpsm::Reason::None) { pump_fail("settings handshake: cannot join"); return; }
        }
        g.plan_ready = true;
        // ENHANCEMENT (test14, online 1 vs 1): 2-player native-room links; the host offers JSP_ONLINE_MODE (read now, kept for the link), the joiner acks
        if (g_one_link && g.plan.total_players == 2 && !g.plan.remotes.empty()) {
            const bool on = one_on();
            g_one.open(jspk::session_tag(g.plan.session_id), g.host, on, t);
            if (g.host) g_one.set_choice(g_one_link_offer);
            g_one_said = -1;
            jsp_native_1v1_built(&g_one_seq);   // a build before this link is not this link's
            one_mirror(t); g_one_plan_block = 0;   // FIX (review 2): the block is right from this moment, not one pump tick later
            std::fprintf(stderr, "[net] 1v1: %s, this PC's JSP_ONLINE_1V1 %s%s\n", g.host ? "host" : "joiner", on ? "on" : "off (always 2 vs 2)",
                         g.host ? (g_one.choice() == jsp1::ONE ? "; offering 1 vs 1 (JSP_ONLINE_MODE=1v1): the start waits for the other PC's answer" : "; offering 2 vs 2") : "; the host decides");
        }
        else g_one_plan_block = 0;   // a 3-4 player plan: no 1 vs 1
        if (g.pick_link) {   // ENHANCEMENT (post-game / pick): player index = peer id (host 0), battle slot of each (its room record index)
            // ENHANCEMENT (test13, JSP_ROLLBACK_PICK_MULTI=1): jspm4::menu_seats. 2 players: test12's mapping (me = host ? 0 : 1, the one remote at me ^ 1).
            // 3-4 players: me = local_peer, slots[peer] = each peer's first slot (peer and slot differ: "slot 2 peer 1"), every remote peer gets each message.
            // FIX (pick7): the players' battle slots must be exactly the planned rollback seats, the ones every session start maps (jsp_native_fight_map)
            const jspm4::Seats ms = jspm4::menu_seats(g.plan, pick_multi_on());
            if (ms.ok && g.flow.open(g.plan.session_id, ms.me, ms.n, ms.slots)) {
                for (int i = 0; i < ms.nto; i++) g.menu_to[i] = ms.to[i];
                g.menu_nto = ms.nto;
                jspg::Config pc; pc.idle_ms = jspg::idle_ms_from(std::getenv(jspg::kIdleKey));
                jspk::Config kc; kc.idle_ms = jspk::idle_ms_from(std::getenv(jspk::kIdleKey));
                g.flow.set_config(pc, kc);
                if (ms.n == 2)
                    std::fprintf(stderr, "[net] postgame: on for this link (2 players, this PC player %d slot %u; prompt idle %u s, pick idle %u s)\n", ms.me,
                                 (unsigned)g.plan.local_first, pc.idle_ms / 1000, kc.idle_ms / 1000);
                else
                    std::fprintf(stderr, "[net] postgame: on for this link (%d players, JSP_ROLLBACK_PICK_MULTI=1; this PC player %d slot %u; battle slot of each player %u/%u/%u/%u; "
                                 "prompt idle %u s, pick idle %u s)\n", ms.n, ms.me, (unsigned)g.plan.local_first, (unsigned)ms.slots[0], (unsigned)ms.slots[1],
                                 (unsigned)ms.slots[2], ms.n > 3 ? (unsigned)ms.slots[3] : 9u, pc.idle_ms / 1000, kc.idle_ms / 1000);
            } else if (g.plan.total_players > 2 && ms.why == jspm4::Why::MultiOff)   // FIX (test11, 4-player): said plainly
                std::fprintf(stderr, "[net] postgame: off for this link (%u players: the after-match menu for 3-4 players needs JSP_ROLLBACK_PICK_MULTI=1 on every PC; after each "
                             "match the room is the game's own, and the next match starts from there)\n", (unsigned)g.plan.total_players);
            else if (g.plan.total_players > 2) std::fprintf(stderr, "[net] postgame: off for this link (%u players: %s)\n", (unsigned)g.plan.total_players, jspm4::why_text(ms.why));
            else std::fprintf(stderr, "[net] postgame: off for this link (the plan is not 2 players on the planned rollback seats 0 and 1)\n");
        }
        if (g.rrz && g.rrz->room_id()) g.presence_room = g.rrz->room_id();
        log("rendezvous", to_string(g.plan.remotes[0].ep) + (g.rrz ? std::string(" via re-psn, path ") + path_name(g.rrz->path()) + ", room " + std::to_string((unsigned long long)g.rrz->room_id()) : std::string()));
        if (g.rrz && !g.rrz->links().empty())   // ENHANCEMENT (4-player online): one line per link, and this PC's slot
            log("rendezvous links", std::to_string((unsigned)g.plan.total_players) + " players, this PC slot " + std::to_string((unsigned)g.plan.local_first) + " peer " + std::to_string((unsigned)g.plan.local_peer) + ": " + jsp4::links_text(g.rrz->links()));
        if (g.rrz) g.path_line = g.rrz->path_line();   // FIX (player wording): no "re-psn" jargon on screen; 4-player: "N of M links through the server"
        g.path_kind = !g.rrz ? 1 : g.rrz->path() == Path::Direct ? 1 : g.rrz->path() == Path::Relay ? 2 : 0;   // direct IP is always direct
        return;
    }
    // The handshake keeps ticking for the whole match (keep-alives, Start retransmits, Cancel handling); after handover() it only stops its own silence checks.
    if (g.host) {
        g.mh->tick(t);
        const jpsm::State st = g.mh->state();
        const uint8_t clients = (uint8_t)(g.plan.roster_mask() & ~1u);   // ENHANCEMENT (4-player online): every client's Hello (0b10 for 2 peers)
        if (st == jpsm::State::Open && (g.mh->hellos() & clients) == clients && g.propose_tries < 20) {
            // The shared graphics profile, not the host's own Model detail / Object draw distance / Shadow range (Caps accepts only the
            // shared value for those); PIPE and render60 as the renderer started (startup evidence is ready here, above).
            jpsm::Values v = jpsm::host_proposal(g.ev.local_values(), g.reader);
            v.v[static_cast<size_t>(jpsm::Id::Rollback)] = 1;
            const jpsm::Reason r = g.mh->propose(v, t);
            g.propose_tries++;
            if (r != jpsm::Reason::None) {
                const jpsm::Id bad = g.mh->bad_id();   // Host::bad_id names the field of a capability / range refusal (ev.fail_id() is only for install failures)
                log("propose refused", std::string(jpsm::explain(r)) + " (field " + jpsm::rule(bad).name + ")");
                if (r != jpsm::Reason::NotReady || g.propose_tries >= 20) {   // only NotReady can change by waiting; every other refusal is deterministic: no retry
                    g.mh->cancel(r);   // the client gets a handshake Cancel with this reason and ends at once with its text
                    // FIX (test14 field): a cheat refusal names the option and the PC (jpsm::cheat_text; review M2: which player in 3-4 player rooms)
                    pump_fail(r == jpsm::Reason::CheatActive
                                  ? jpsm::cheat_text(jpsm::cheat_where_host(g.mh->bad_peer(), g.mh->host_slot()), bad, plan_player_of(g.mh->bad_peer()))
                                  : std::string("host settings refused: ") + jpsm::explain(r));
                }
            }
        }
        if (st == jpsm::State::Ready) {
            // ENHANCEMENT (test14, Ranked Match): the host decides ONCE, before its Start, for every PC: a fight already drawn here or on a client (its Ack flag)
            // cancels this match on all of them; the clients follow (they never cancel on their own for it)
            // ENHANCEMENT (test15): and only when every PC agrees whether the link is ranked (jrk::host_decide over the clients' kAckRanked)
            jrk::Policy hp; hp.host_decides = g_rk_decides.load(); hp.agree = g_rk_agree.load();
            const jrk::Go go = jrk::host_decide(hp, g_fight_drawn.load(), g.mh->ack_flags(), g.mh->ack_flags_all(), jpsm::kAckFightDrawn, jpsm::kAckRanked);
            if (go != jrk::Go::Start) {
                if (go == jrk::Go::CancelMismatch)
                    std::fprintf(stderr, "[net] ranked: host decision: cancel (this PC's link %s the ranked rules; client flags any %02X all %02X)%s\n", hp.agree ? "has" : "does not have",
                                 (unsigned)g.mh->ack_flags(), (unsigned)g.mh->ack_flags_all(),
                                 hp.agree ? "" : ": a client has JSP_ROLLBACK_RANKED=1 and this PC does not (or this PC does not see a ranked room): every PC needs the same setting");
                else
                    std::fprintf(stderr, "[net] ranked: host decision: cancel (fight already drawn: here %s, on a client %s)\n", g_fight_drawn.load() ? "yes" : "no",
                                 (g.mh->ack_flags() & jpsm::kAckFightDrawn) ? "yes" : "no");
                g.mh->cancel(jpsm::Reason::SessionRefused);
                pump_fail(go == jrk::Go::CancelMismatch ? jrk::mismatch_text() : jrk::late_text());
            } else g.mh->start(0);
        }
        if (jpsm::terminal(st) && st != jpsm::State::Ended && g.mh->reason() == jpsm::Reason::CheatActive)   // FIX (review L4): the field in the log only
            std::fprintf(stderr, "[net] cheat refusal: peer %u (player %d), field %s\n", (unsigned)g.mh->bad_peer(), plan_player_of(g.mh->bad_peer()), jpsm::rule(g.mh->bad_id()).name);
        if (jpsm::terminal(st) && st != jpsm::State::Ended)
            pump_fail(g.mh->reason() == jpsm::Reason::CheatActive   // FIX (test14 field): a client's Reject names its option (review M2: and which player)
                          ? jpsm::cheat_text(jpsm::cheat_where_host(g.mh->bad_peer(), g.mh->host_slot()), g.mh->bad_id(), plan_player_of(g.mh->bad_peer()))
                          : std::string("match cancelled: ") + (g.mh->reason() == jpsm::Reason::HostCancelled && g_close_peer_left.load() ? "the other player left" : jpsm::explain(g.mh->reason())));
        if (st == jpsm::State::Started) g.m2_started = true;
        // ENHANCEMENT (same-link rematch): a re-armed host waiting for its client's Hello says which match it is at, so a client that is still behind follows
        // (jsp_net_match.h; the first match on a link sends nothing new)
        if (g.match_k > 0 && st == jpsm::State::Open && (g.mh->hellos() & clients) != clients && t >= g.beacon_next) {
            g.beacon_next = t + 1000;
            const std::vector<uint8_t> b = match_beacon(g.plan.session_id, g.match_k);
            for (const PeerSlots& r : g.plan.remotes) if (!(g.mh->hellos() & (1u << r.peer))) g.link->send(r.peer, b.data(), b.size());   // 2 peers: peer 1, as before
        }
    } else {
        // ENHANCEMENT (test14): every client reports it; only a ranked host acts on it. (test15) and whether its link has the ranked rules (kAckRanked)
        // FIX (test15 field): read at each Ack (rk_ack_flags, set_ack_source before join), not here: the first Ack can go out before this tick
        g.mc->tick(t);
        const jpsm::State st = g.mc->state();
        // FIX (test14 field): a cheat refusal says which PC. A Cancel (State::Cancelled) is the host's and carries no field; this PC's own Reject
        // (State::Failed) knows its field. A Cancel no longer names a field (it always said JSP_ROLLBACK, the default).
        if (jpsm::terminal(st) && st != jpsm::State::Ended) {
            const bool cancel = st == jpsm::State::Cancelled;
            if (g.mc->reason() == jpsm::Reason::CheatActive) {   // FIX (review M2): a Cancel in a room of 3-4 players blames no one; L4: the field in the log only
                if (!cancel) std::fprintf(stderr, "[net] cheat refusal: this PC, field %s\n", jpsm::rule(g.mc->bad_id()).name);
                pump_fail(jpsm::cheat_text(jpsm::cheat_where_client(cancel, (int)g.plan.total_players), g.mc->bad_id()));
            }
            else pump_fail(std::string("match cancelled: ") + jpsm::explain(g.mc->reason()) + (cancel ? std::string() : std::string(" (field ") + jpsm::rule(g.mc->bad_id()).name + ")"));
        }
        if (st == jpsm::State::Started) g.m2_started = true;
    }
}

// ENHANCEMENT (same-link rematch): arms match k on the open link (the plan is known): new handshake objects under that match's session id (jsp_net_match.h) and
// Phase::Handshake; the old objects go (with any settings layer they still own). Main thread, never while a match runs (end_with first). false: no plan yet.
bool match_arm(uint32_t k)
{
    {
        std::lock_guard<std::mutex> lk(g.pump.mutex());
        if (!g.plan_ready) return false;
        g.mh.reset(); g.mc.reset();
        g.match_k = k; g.beacon_next = 0; g.propose_tries = 0; g.hs_last = -2;
        g.m2_started = false;
        // FIX (review 2, 2): a build no session start has used yet is this match's (the pick's quick READY can build before this arm)
        if (g_one.relabel(k, now_ms())) std::fprintf(stderr, "[net] 1v1: the last build is match %u's (it came before the match was armed): reported again\n", (unsigned)k);
        { std::lock_guard<std::mutex> tl(g.txt_mu); g.m2_text.clear(); g.m2_quiet = false; }
        g.m2_ended = false;
        const uint64_t sid = match_session_id(g.plan.session_id, k), t = now_ms();
        bool ok;
        if (g.host) { g.mh.reset(new jpsm::Host(*g.link, g.ev, g.caps, 0)); ok = g.mh->begin(sid, g.plan.roster_mask(), sid ^ 0x5eedull, t) == jpsm::Reason::None; }   // ENHANCEMENT (4-player online): every peer
        else { g.mc.reset(new jpsm::Client(*g.link, g.ev, g.caps, g.plan.local_peer)); g.mc->set_ack_source(rk_ack_flags); ok = g.mc->join(sid, 0, t) == jpsm::Reason::None; }   // FIX (test15 field)
        if (!ok) pump_fail("settings handshake: cannot begin match " + std::to_string(k));
    }
    g.settings_shown_ms = 0;
    g.phase = Phase::Handshake;
    log("match armed", "match " + std::to_string(k) + " on the same link (" + (g.host ? "host" : "client") + ")");
    return true;
}

// ---- the game side of the glue ----------------------------------------------------------------------------------------------------------------------------
class GameGlue : public IGlueGame {
public:
    uint32_t done() override { return g.done_now; }
    bool commit(uint32_t tick, uint32_t* hash, uint32_t* token) override
    {
        // ENHANCEMENT (test14, Ranked Match): a ranked link arms the takeover here, at the session's first save: GekkoNet saves only once every remote session
        // is connected (AllActorsValid), and the words arm writes must be in this snapshot (the first rollback target), as start_session's arm is otherwise
        if (g_rk.arm_pending) {
            g_rk.arm_pending = false;
            if (!jsp_native_fight_arm(1)) { log("ranked", "the game's online fight could not be taken over at the first save (no share pad): ending the session"); return false; }
            std::fprintf(stderr, "[net] native fight taken over at the first save (tick %u, the other PC's session connected): battle slot %d = rollback slot %u\n", tick, jsp_native_fight_slot(), (unsigned)g.plan.local_first);
            g_rk.took_over = true;   // ENHANCEMENT (test15): this match's result now depends on the rollback session (jrk::end_kind)
        }
        const int64_t t0 = g.bench ? qpc_now() : 0;
        const int r = jsp_snapshot_ext_commit(tick, g.ctx, hash);
        if (g.bench) g.bs.save.add(qpc_ms(t0, qpc_now()));
        if (r == 0 && g_nc_storm.load()) { log("snapshot commit stopped", kNullCallEnd); g.sess.abort(kNullCallEnd); return false; }   // FIX (test13): the end names the loop
        if (r == 0) { log("snapshot commit failed", std::to_string(tick)); return false; }
        if (r == 2) { log("snapshot layout changed", "older rollback targets are gone: ending the session"); return false; }
        const uint32_t raw = *hash;
        if (raw == 0) { log("no per-tick hash (the fight hash tap gave 0): the session cannot check state", std::to_string(tick)); return false; }   // raw 0 is never mixed or hidden
        if (jsp_snapshot_ext_rsx_write_hazard()) { log("RSX wrote into guest memory with a commit pending (JSP_NET_RSX_WRITE_GUARD=0 turns the guard off)", std::to_string(tick)); return false; }
        if (jsp_snapshot_ext_pool_evicted() != 0) { log("snapshot ring pool too short: an entry was evicted early", std::to_string(tick)); return false; }
        *hash = raw ^ ((tick - g.base) * 2654435761u);   // the session-relative tick number is part of the checksum (the base is each PC's own tick count at the session start)
        if (*hash == 0) *hash = 1;
        *token = ++serial_;
        regs_save(tick);
        if ((int)(tick - g.base) - 1 < g.sess.final_frame()) page_dump(tick);   // DIAGNOSTIC (JSP_NET_PAGE_DUMP): only a confirmed tick (its save frame is final)
        ko_record(tick);   // FIX (a missed KO): every save, predicted or not (ko_scan ends the match once the tick is confirmed)
        if (g_ghost_net) jsp_ghost_net_save((int)(tick - g.base) - 1, g.fight_seen ? 1 : 0, g.sess.final_frame());   // ENHANCEMENT (ghost, online): read only
        report_commit(tick, *hash, raw);
        if (!g.bench && tick_log()) std::fprintf(stderr, "[net] commit tick=%u hash=%08x raw=%08x\n", tick, *hash, raw);   // a two-instance test compares the LAST commit line per tick across the two peers (the bench: no per-tick lines, they would be timed)
        return true;
    }
    // ENHANCEMENT (rollback latency, JSP_ROLLBACK_SKIP_FINAL): a save GekkoNet can never load again: the same checksum as commit(), no snapshot (no freeze, no copy).
    bool hash_only(uint32_t tick, uint32_t* hash) override
    {
        if (g_rk.arm_pending) return false;   // ENHANCEMENT (test14): the first save of a ranked session is a full commit (it arms the takeover)
        const uint32_t raw = jsp_snapshot_ext_hash(tick);
        if (raw == 0) return false;   // no hash for this tick: the full commit runs (and reports it)
        *hash = raw ^ ((tick - g.base) * 2654435761u);
        if (*hash == 0) *hash = 1;
        report_commit(tick, *hash, raw);
        regs_save(tick);
        page_dump(tick);   // DIAGNOSTIC (JSP_NET_PAGE_DUMP): a confirmed tick
        ko_record(tick);
        if (g_ghost_net) jsp_ghost_net_save((int)(tick - g.base) - 1, g.fight_seen ? 1 : 0, g.sess.final_frame());   // ENHANCEMENT (ghost, online): read only
        if (!g.bench && tick_log()) std::fprintf(stderr, "[net] commit tick=%u hash=%08x raw=%08x final-no-snapshot\n", tick, *hash, raw);
        return true;
    }
    bool rollback(uint32_t tick) override
    {
        // A rollback to the tick just completed restores nothing the simulation did: it would only undo what background threads (the file loader, decoders)
        // wrote since that tick's save, while their host-side state (file offsets, signalled events) moves on, and a loading screen then never finishes
        // (the depth-1 bench stalled before every fight). Kept as it is, at no cost.
        if (tick == g.done_now) return true;
        const int64_t t0 = g.bench ? qpc_now() : 0;
        const int rr = jsp_snapshot_ext_rollback(g.done_now, tick, g.ctx);
        const bool ok = rr == 1;
        if (g.bench) g.bs.restore.add(qpc_ms(t0, qpc_now()));
        // FIX (test13, room 34): refused before any memory was touched (a helper thread is still away from where the save saw it): this fight ends in order, the
        // snapshot is not failed, so the room and the link go on (the other PCs are told by the failure Cancel and re-arm, as after any failure on another player)
        if (rr == 3) {
            std::fprintf(stderr, "[net] rollback to tick %u (session tick %u, %u deep) refused: a game helper thread was busy; nothing was restored, this fight ends, the room stays\n",
                         tick, tick - g.base, g.done_now - tick);
            g_rep.note("rollback to session tick " + std::to_string(tick - g.base) + " (" + std::to_string(g.done_now - tick) + " deep) refused: a helper thread was away from its save-time wait site");
            g.sess.abort("rollback refused (a game helper thread was busy at the restore; nothing was restored)");
            return false;
        }
        if (!ok && g_nc_storm.load()) { log("snapshot rollback stopped", kNullCallEnd); g.sess.abort(kNullCallEnd); return false; }
        if (!ok) { log("snapshot rollback failed", std::to_string(tick)); return false; }
        jpnb::note_rollback(g.bv, (int64_t)g.done_now - (int64_t)tick);
        adapt_note_rollback((int64_t)g.done_now - (int64_t)tick);   // ENHANCEMENT (adaptive input delay, rule 2): the depth trigger
        if (perf_on()) jpperf::on_rollback(g_perf, perf_now(), (int64_t)g.done_now - (int64_t)tick);   // ENHANCEMENT (match perf summary)
        if (perf_on() && hitch_on()) jph::add_rollback(g_hz.gap, g.done_now - tick);   // DIAGNOSTIC (per-hitch line)
        g_rep.rollback(g.done_now - g.base, g.done_now - tick);
        fs_after_restore();   // FIX (test14 review): the restored CRI events count as posted until each file thread checked its flag again
        // the audio goes back with the tick (the mix thread is idle here). FIX (audio rewind dropped blocks): the save of tick T is taken at the boundary BEFORE that boundary raises
        // the audio to blocks_at(T), so the snapshot holds the guest's audio at blocks_at(T - 1): rewinding to blocks_at(T) dropped 6-7 blocks per rollback
        // (voices ended later on the copy with more rollbacks). The boundary that follows mixes them again.
        if (g_ps3_audio_lock_target >= 0) ps3_audio_lock_rewind(tick > g.base ? audio_blocks_at(tick - 1) : 0);
        g_ko.drop_after(tick);   // FIX (a missed KO): those ticks run again; their re-saves record them anew
        if (g_ghost_net) jsp_ghost_net_rollback((int)(tick - g.base) - 1);   // ENHANCEMENT (ghost, online): the held rows above the target go (re-saved)
        const uint32_t regs_skips = regs_restore(tick);   // FIX (helper thread registers): back to what they held at that save
        if (regs_skips) {   // FIX (test13): logged per thread in regs_restore; the report keeps the first ones
            if (g_regs_skip_lines <= 4) g_rep.note("helper thread registers: " + std::to_string(regs_skips) + " not written back at the rollback to session tick " + std::to_string(tick - g.base) + " (see the log)");
            // FIX (test13 review): the memory is already at `tick`: the end (stepper replay off, the local continuation) must see that tick
            if (regs_skip_fail_on()) { g.done_now = tick; g.sess.abort("helper thread registers could not be written back after a rollback (JSP_NET_REGS_SKIP_FAIL=1)"); return false; }
        }
        g.done_now = tick;
        if (!g.bench && tick_log()) std::fprintf(stderr, "[net] rollback to tick=%u (longest game-thread stretch without a session call since the last rollback: %u ms, keepalive polls so far: %llu)\n", tick, g.sess.take_max_gap_ms(), (unsigned long long)g.sess.keepalive_polls());
        return true;
    }
    void local_pad(uint8_t, uint8_t wire[8]) override
    {
        uint8_t canon[8];
        if (!jsp_stepper_local_pad(0, canon)) { jsi::Pad n; n.connected = true; const auto b = n.pack(); for (int i = 0; i < 8; i++) canon[i] = b[i]; }
        if (!g.feed.empty()) {   // replay-driven bench: the recorded fight's input of this update
            if (g.feed_i < g.feed.size()) { for (int i = 0; i < 8; i++) canon[i] = g.feed[g.feed_i][i]; g.feed_i++; }
            else { jsi::Pad n; n.connected = true; const auto b = n.pack(); for (int i = 0; i < 8; i++) canon[i] = b[i];
                   if (!g.feed_end_said) { g.feed_end_said = true; std::fprintf(stderr, "[net] rollback bench: the recorded inputs ended at update %zu\n", g.feed_i); } }
        }
        // ENHANCEMENT (rollback, A/B, off by default): JSP_NET_STICK_DEADZONE=N (0..64) sends a stick within N of centre as centred, and
        // JSP_NET_STICK_LEVELS=L (2..128) rounds each axis's deflection to L steps over the full range. The value sent is what both PCs simulate, so nothing has to
        // agree; it removes the mispredictions of stick jitter. Measured on a recorded fight (build/replays, replay_inputs.py): 954 input changes, 731 with
        // dead zone 24 and 4 levels, 782 with 8 levels; the dead zone alone 901. Not a default until a fight confirms the game ignores the dropped precision.
        { static const int dz = [] { char b[16] = {}; const int v = jsp_setting_get("JSP_NET_STICK_DEADZONE", b, sizeof b) ? std::atoi(b) : 0; return v < 0 ? 0 : v > 64 ? 64 : v; }();
          static const int lv = [] { char b[16] = {}; const int v = jsp_setting_get("JSP_NET_STICK_LEVELS", b, sizeof b) ? std::atoi(b) : 0; return v < 2 ? 0 : v > 128 ? 128 : v; }();
          for (int i = 2; i <= 5 && (dz || lv); i++) {
              int d = (int)canon[i] - 128;
              if (d > -dz && d < dz) d = 0;
              else if (lv) { const int step = 256 / lv; d = (d >= 0 ? d + step / 2 : d - step / 2) / step * step; }
              canon[i] = (uint8_t)(d + 128 < 0 ? 0 : d + 128 > 255 ? 255 : d + 128);
          } }
        // TEST (A/B, JSP_NET_LOAD_NEUTRAL=1): until the fight HUD is drawn, the input sent is the neutral pad (no rollback before the fight). Not usable as is:
        // the first pre-fight step (task count 0x0B) waits for a press; with neutral input a two-copy match stayed there 4,700 ticks (0 desyncs, 30 ticks/s).
        { static const bool ln = [] { char b[8] = {}; return jsp_setting_get("JSP_NET_LOAD_NEUTRAL", b, sizeof b) && b[0] == '1'; }();
          if (ln && !g.fight_seen && !g.bench) { jsi::Pad n; n.connected = true; const auto b = n.pack(); for (int i = 0; i < 8; i++) canon[i] = b[i]; } }
        pad_pack_to_wire(canon, wire);   // the device is physical port 0 on every machine; the table slot it feeds is the plan's local slot
        if (perf_on()) jpperf::on_local(g_perf, perf_now(), (uint16_t)(canon[0] | (canon[1] << 8)), g.bv.delay);   // ENHANCEMENT (match perf summary): the press sample; FIX: + the delay = its frame
    }
    void advanced(int32_t frame, bool rolling_back, const jsi::Pad* in, unsigned players) override   // ENHANCEMENT (match perf summary): the press's frame
    {
        if (perf_on() && g.plan.local_first < players) jpperf::on_advance(g_perf, frame, rolling_back, in[g.plan.local_first].buttons);
        if (g_ghost_net) {   // ENHANCEMENT (ghost, online): every slot's input of this frame (the last delivery of a frame is its confirmed one)
            uint8_t w[8 * jsi::kSlots] = {};
            const unsigned np = players < (unsigned)jsi::kSlots ? players : (unsigned)jsi::kSlots;
            for (unsigned p = 0; p < np; p++) { const auto b = in[p].pack(); for (int i = 0; i < 8; i++) w[8 * p + i] = b[i]; }
            jsp_ghost_net_input(frame, w, (int)np);
        }
    }
private:
    // ENHANCEMENT (online match end): the guest memory now holds a CONFIRMED tick's state (both PCs simulated it with the same inputs), so the KO counters read
    // here agree on both: the first confirmed tick with a winner ends the match (boundary, end_match_over). The counters are guest heap words and roll back
    // with the snapshot, so a predicted KO that a rollback undoes is never seen here. Time-up: the round result object (jsp_fight_end_state), also guest heap.
    // FIX (a missed KO): recorded on every save (the guest memory holds that tick's state, predicted or confirmed); ko_scan decides once the tick is final.
    static void ko_record(uint32_t tick)
    {
        // not before this session saw the fight HUD drawn: jsp_game.cpp finds the KO counters at that draw, and until then the addresses may still name the
        // previous fight's (freed) objects. ASSUMPTION: the HUD draw re-finds them for every fight.
        if (g.bench || g.match_winner || !g.fight_seen) return;
        int w = jsp_fight_ko_winner();
        if (w <= 0) { const int e = jsp_fight_end_state(); if (e > 0) w = e; }   // 1 / 2: the game's judge named the winner; 3: time up, winner not written yet
        g_ko.record(tick, w);
    }
    uint32_t serial_ = 100;
} g_game_glue;
// FIX (a missed KO): the earliest recorded winner whose tick is confirmed (its save frame is below GekkoNet's final frame, the test confirmed() used) ends the
// match: both PCs confirm the same ticks with the same inputs, so they end on the same tick whichever of them saved it while predicted. Main thread (boundary).
void ko_scan()
{
    if (g.bench || g.match_winner) return;
    const int ff = g.sess.final_frame();
    if (ff < 0) return;
    uint32_t best = 0;
    const int bw = g_ko.earliest_covered(g.base, ff, &best);
    if (!bw) return;
    g.match_winner = bw;
    std::fprintf(stderr, "[net] match over at confirmed tick %u (session-relative): %s\n", best - g.base, bw == 1 ? "red wins" : bw == 2 ? "blue wins" : "time up");
}
// FIX (review of PR 248): the result a disconnect may keep, only one covered by the live confirmation watermark (jkr::disconnect_result). A predicted
// KO / time-up above it ends the match as a disconnect, as a disconnect without any recorded result. Main thread (boundary, the Disconnected event).
int ko_after_disconnect()
{
    g_ko_live.lost();
    uint32_t at = 0, any_at = 0;
    const int w = jkr::disconnect_result(g_ko, g.base, g_ko_live, &at);
    const int any = g_ko.earliest_any(&any_at);
    if (w) std::fprintf(stderr, "[net] the opponent left after a confirmed result at tick %u (session-relative; live confirmed up to frame %d)\n", at - g.base, g_ko_live.ff);
    else if (any) std::fprintf(stderr, "[net] the opponent left; %d predicted result(s) from tick %u (session-relative) are above the live confirmed frame %d: ignored, a disconnect\n",
                               g_ko.uncovered(g.base, g_ko_live.ff), any_at - g.base, g_ko_live.ff);
    return w;
}
std::string match_over_text(int w) { return jkr::match_over_text(w); }
// ENHANCEMENT (test15, ranked on rollback, jsp_net_ranked.h tail_step): true = end the match now. A ranked link: from the confirmed KO on, no more
// prediction (every tick on every PC's real inputs), and the end once this PC's newest tick is confirmed and kTailTicks past the KO (or kTailMs passed).
// ff: GekkoNet's final frame read with this boundary's events (no Disconnected among them). Main thread.
bool rk_tail(int ff)
{
    const jrk::Policy p = g_rk.link ? g_rk.lp : jrk::Policy();
    if (g.bench || !p.confirmed_end) return true;
    const uint64_t now = GetTickCount64();
    if (!g_rk.tail_on) {
        uint32_t at = 0;
        g_ko.earliest_covered(g.base, ff < 0 ? g.sess.final_frame() : ff, &at);
        g_rk.tail_on = true; g_rk.tail_ko = at ? at : g.done_now; g_rk.tail_since = now;
        g.sess.hold_predictions();
        std::fprintf(stderr, "[net] ranked: confirmed KO at tick %u (session-relative); the confirmed tail: no more prediction, the end once tick %u+ is confirmed (at most %u ms)\n",
                     g_rk.tail_ko - g.base, g_rk.tail_ko + jrk::kTailTicks - g.base, (unsigned)jrk::kTailMs);
    }
    const jrk::Tail t = jrk::tail_step(p, g_rk.tail_ko, g.done_now, g.base, ff, g_rk.tail_since, now);
    if (t == jrk::Tail::Wait) return false;
    g_rk.tail_ok = t == jrk::Tail::EndConfirmed;
    std::fprintf(stderr, "[net] ranked: the tail %s after %llu ms: tick %u (session-relative), final frame %d\n", g_rk.tail_ok ? "drained" : "did NOT drain",
                 (unsigned long long)(now - g_rk.tail_since), g.done_now - g.base, ff);
    return true;
}

// WORKAROUND TO REPLACE (a bound, not a cause): the commit gate waits for the frame pipeline threads to reach their park points; a slow frame (a cold pipeline build took 4.4 s on a client and
// 14 s on a host in two-copy tests) keeps them away. The session network is polled while the gate waits (idle hook); every other long stretch on the game thread (a replayed
// frame, flips, vblank acks, a pipeline build before the boundary) is NOT covered by the hook: NetSession's keepalive thread polls whenever the game thread has not (GekkoNet's Poll
// sends the 250-500 ms health ping the peer's disconnect timer counts). This constant is only the point where a gate that never clears is declared hung. Warm pipeline caches shorten the frames.
constexpr unsigned kGateBudgetMs = 15000;

// ENHANCEMENT (replay-driven tests): JSP_ROLLBACK_INPUTS=<a replay_dump csv> feeds this copy's local player from a recorded fight, one row per session update
// (JSP_ROLLBACK_INPUTS_SKIP=N starts N rows in, so two copies fed from one recording do not press alike). Bench and two-copy test runs only; the pad is not read.
// DIAGNOSTIC (JSP_NET_TASK_WATCH=1, local test only): a hardware write watchpoint (DR0) on the game's task count 0x0094DEC4, set on every thread of the
// process when a session starts. Each write logs the writing thread, the new count, the tick and the host call stack as jsp+0xRVA frames (the recompiled
// functions func_XXXXXXXX, symbolized afterwards with llvm-nm), i.e. the guest call chain that added or removed a task.
} // namespace
#include <tlhelp32.h>
extern uint8_t* vm_base;
namespace {
std::atomic<uint32_t> g_wp_tick{0};
struct WpHit { uint32_t tid, tick, count, nf; uint64_t fr[24]; };
uint32_t g_wp_addr[4] = {0, 0, 0, 0}; uint64_t g_wp_last[4] = {0, 0, 0, 0};
WpHit g_wp_ring[256]; std::atomic<uint32_t> g_wp_w{0}; uint32_t g_wp_r = 0;
// No formatting, lock or allocation here: a rollback writes the word while the other threads are frozen (one may hold the stdio lock); printed by task_watch_flush.
LONG CALLBACK task_watch_veh(EXCEPTION_POINTERS* ep)
{
    if (ep->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || !(ep->ContextRecord->Dr6 & 0xF)) return EXCEPTION_CONTINUE_SEARCH;
    const int which = (ep->ContextRecord->Dr6 & 1) ? 0 : (ep->ContextRecord->Dr6 & 2) ? 1 : (ep->ContextRecord->Dr6 & 4) ? 2 : 3;
    ep->ContextRecord->Dr6 = 0;
    if (g.stepper.replaying()) return EXCEPTION_CONTINUE_EXECUTION;   // restores and re-runs: not the question
    if (g_wp_addr[which]) {   // camera watch: only a change of the watched 8 bytes, and at most 48 records
        const uint64_t v = vm_read64(g_wp_addr[which]);
        if (v == g_wp_last[which]) return EXCEPTION_CONTINUE_EXECUTION;
        g_wp_last[which] = v;
        if (g_wp_w.load() >= 48) return EXCEPTION_CONTINUE_EXECUTION;
    }
    const uint32_t i = g_wp_w.fetch_add(1);
    if (i - g_wp_r >= 256) return EXCEPTION_CONTINUE_EXECUTION;
    WpHit& h = g_wp_ring[i & 255];
    const uint64_t base = (uint64_t)GetModuleHandleA(nullptr);
    h.tid = GetCurrentThreadId(); h.tick = g_wp_tick.load(); h.count = (uint32_t)which; h.nf = 0;
    CONTEXT cx = *ep->ContextRecord;   // walk the WRITER's stack (x64 unwind data), not the handler's
    for (int f = 0; f < 24 && cx.Rip; f++) {
        h.fr[h.nf++] = cx.Rip - base;
        DWORD64 ib = 0; PRUNTIME_FUNCTION rf = RtlLookupFunctionEntry(cx.Rip, &ib, nullptr);
        if (!rf) { cx.Rip = *(DWORD64*)cx.Rsp; cx.Rsp += 8; continue; }   // leaf function
        void* hd = nullptr; DWORD64 est = 0;
        RtlVirtualUnwind(UNW_FLAG_NHANDLER, ib, cx.Rip, rf, &cx, &hd, &est, nullptr);
    }
    return EXCEPTION_CONTINUE_EXECUTION;
}
void task_watch_flush()   // boundary, main thread, nothing frozen
{
    const uint32_t w = g_wp_w.load();
    for (; g_wp_r != w; g_wp_r++) {
        const WpHit& h = g_wp_ring[g_wp_r & 255];
        char line[700]; int n = std::snprintf(line, sizeof line, "[taskwp] thread=%lu main=%d tick=%u dr=%u stack", (unsigned long)h.tid, h.tid == GetCurrentThreadId() ? 1 : 0, h.tick, h.count);
        for (uint32_t f = 0; f < h.nf && n < (int)sizeof line - 24; f++) if (h.fr[f] < 0x10000000ull) n += std::snprintf(line + n, sizeof line - n, " jsp+0x%llx", (unsigned long long)h.fr[f]);
        std::fprintf(stderr, "%s%c", line, 10);
    }
}
DWORD WINAPI task_watch_arm(void*)
{
    const DWORD self = GetCurrentThreadId(), pid = GetCurrentProcessId();
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    THREADENTRY32 te; te.dwSize = sizeof te; int armed = 0;
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != pid || te.th32ThreadID == self) continue;
        HANDLE h = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, te.th32ThreadID);
        if (!h) continue;
        if (SuspendThread(h) != (DWORD)-1) {
            CONTEXT c = {}; c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
            if (GetThreadContext(h, &c)) {
                if (g_wp_addr[0]) {   // camera watch: DR0 = cam+0x10, DR1 = cam+0xF0, 8 bytes each, write
                    c.Dr0 = (DWORD64)(vm_base + g_wp_addr[0]); c.Dr1 = (DWORD64)(vm_base + g_wp_addr[1]);
                    c.Dr7 = (c.Dr7 & ~0xFF000Full) | 1ull | 4ull | (1ull << 16) | (2ull << 18) | (1ull << 20) | (2ull << 22);
                } else {
                    c.Dr0 = (DWORD64)(vm_base + 0x0094DEC4u);
                    c.Dr7 = (c.Dr7 & ~0xF0003ull) | 1ull | (1ull << 16) | (3ull << 18);   // L0, write, 4 bytes
                }
                if (SetThreadContext(h, &c)) armed++;
            }
            ResumeThread(h);
        }
        CloseHandle(h);
    }
    CloseHandle(snap);
    std::fprintf(stderr, "[taskwp] watchpoint on 0x0094DEC4 armed on %d threads\n", armed);
    return 0;
}
extern "C" uint32_t jsp_fight_hash_cam_addr(int i);
// DIAGNOSTIC (JSP_NET_CAM_WATCH=1): 60 ticks after the fight HUD, watch camera 0 (+0x10 and +0xF0) and log the first changes with the writer's stack.
void cam_watch_maybe(uint32_t hud_tick)
{
    static bool done = false;
    char b[8] = {};
    if (done || !(jsp_setting_get("JSP_NET_CAM_WATCH", b, sizeof b) && b[0] == '1') || g.done_now != hud_tick + 60) return;
    const uint32_t c = jsp_fight_hash_cam_addr(0);
    if (!c) return;
    done = true;
    g_wp_addr[0] = c + 0x10; g_wp_addr[1] = c + 0xF0; g_wp_last[0] = vm_read64(c + 0x10); g_wp_last[1] = vm_read64(c + 0xF0);
    AddVectoredExceptionHandler(1, task_watch_veh);
    HANDLE t = CreateThread(nullptr, 0, task_watch_arm, nullptr, 0, nullptr);
    if (t) { WaitForSingleObject(t, 5000); CloseHandle(t); }
    std::fprintf(stderr, "[taskwp] camera watch armed at tick %u on %08X\n", g.done_now, c);
}
void task_watch_start()
{
    char b[8] = {};
    if (!(jsp_setting_get("JSP_NET_TASK_WATCH", b, sizeof b) && b[0] == '1')) return;
    AddVectoredExceptionHandler(1, task_watch_veh);
    HANDLE t = CreateThread(nullptr, 0, task_watch_arm, nullptr, 0, nullptr);
    if (t) { WaitForSingleObject(t, 5000); CloseHandle(t); }
}
// TEST (A/B): JSP_ROLLBACK_START=fight starts a match session at the first fight HUD draw instead of the camera anchor (see boundary()). Not the default: the
// tick count spent loading then differs between the PCs, and per-tick state the checksum does not cover drifts (the CPU opponent acted 1 tick apart, two-copy test).
extern "C" volatile uint32_t g_hud_calls;   // jsp_game.cpp: calls of the fight HUD draw
bool start_at_anchor() { static const bool v = [] { char b[16] = {}; const char* g = gated_get("JSP_ROLLBACK_START", b, sizeof b); return !(g && !std::strcmp(g, "fight")); }(); return v; }
void load_feed()
{
    char fp[400] = {}, sk[16] = {};
    // FIX (review of split PR A): both are gated (jsp_net_debug_gate.h): set on one PC alone, that PC would play the recording while the match goes on.
    if (!g.feed.empty() || !gated_get("JSP_ROLLBACK_INPUTS", fp, sizeof fp)) return;
    const char* sv = gated_get("JSP_ROLLBACK_INPUTS_SKIP", sk, sizeof sk);
    const unsigned skip = sv ? (unsigned)std::strtoul(sv, nullptr, 10) : 0u;
    unsigned row = 0;
    if (FILE* fi = std::fopen(fp, "rb")) {
        char line[256];
        while (std::fgets(line, sizeof line, fi)) {
            if (line[0] < '0' || line[0] > '9') continue;   // "# meta" and the header
            unsigned t = 0, bt = 0, lx = 128, ly = 128, rx = 128, ry = 128, cn = 1;
            if (std::sscanf(line, "%u,%u,%u,%u,%u,%u,%u", &t, &bt, &lx, &ly, &rx, &ry, &cn) < 6) continue;
            if (row++ < skip) continue;
            jsi::Pad pd; pd.buttons = (uint16_t)bt; pd.lx = (uint8_t)lx; pd.ly = (uint8_t)ly; pd.rx = (uint8_t)rx; pd.ry = (uint8_t)ry; pd.connected = cn != 0;
            g.feed.push_back(pd.pack());
        }
        std::fclose(fi);
    }
    std::fprintf(stderr, "[net] TEST: %zu recorded input ticks from %s drive the local player (skipped %u)%s\n", g.feed.size(), fp, skip,
                 g.feed.empty() ? " (NONE: the file is missing or empty; the pad is used)" : "");
}
// FIX (test17, Ranked 2 vs 2 on rollback, jsp_net_seat.h; testers' test15 bundles, room 64): a ranked room's records are empty before its first fight, so a
// 3-4 player ranked link is planned by the member order, and the builder then seats the players by pair (records 1/4/2/3): three PCs refused the session.
// Each PC now sends its seat (member, plan slot, place in the builder's records) once the builder filled the records, and every PC remaps the rollback slots
// at the session start from the seats of all PCs, checked against its own records (jseat::decide), or refuses. Ranked links of 3-4 players only.
bool seat_read(jsp4::RoomView* rv, uint16_t* me)   // two readings of the records that agree (racy guest reads)
{
    jsp4::RoomView a, b; uint16_t ma = 0, mb = 0; uint8_t ca[4] = {1, 1, 1, 1}, cb[4] = {1, 1, 1, 1};
    if (!jsp_native_room_read(a.member, ca, &ma) || !jsp_native_room_read(b.member, cb, &mb)) return false;
    for (int i = 0; i < 4; i++) { a.com[i] = ca[i] != 0; b.com[i] = cb[i] != 0; if (a.com[i] != b.com[i] || a.member[i] != b.member[i]) return false; }
    if (ma != mb) return false;
    *rv = a; *me = ma; return true;
}
// This PC's seat, once the records are exact (main thread: every tick while armed, and at the session start). Cheap once made.
void seat_prepare()
{
    if (!jseat::applies(g_rk.link, (int)g.plan.total_players) || test_bots()) return;
    std::lock_guard<std::mutex> lk(g.pump.mutex());
    if (g_seat.match != g.match_k) seat_reset(g.match_k);
    g_seat.on = true;
    if (g_seat.own_ready || g_seat.decided) return;
    jsp4::RoomView rv; uint16_t me = 0;
    if (!seat_read(&rv, &me)) return;
    jseat::Seat s;
    const jseat::Own o = jseat::own_seat(rv, me, (int)g.plan.total_players, g.plan.local_first, &s);
    if ((int)o != g_seat.own_said) {
        g_seat.own_said = (int)o;
        if (o != jseat::Own::Ok) std::fprintf(stderr, "[net] ranked seats: this PC's seat waits: %s (member %u, records %s)\n", jseat::own_text(o), (unsigned)me, jseat::records_text(rv).c_str());
    }
    if (o != jseat::Own::Ok) return;
    g_seat.own = s; g_seat.own_ready = true; g_seat.got.got(s.plan_slot, s);
    jseat::encode(g.plan.session_id, g.match_k, s, g_seat.tx);
    g_seat.tx_next = 0; g_seat.tx_until = now_ms() + jseat::kTxForMs;
    std::fprintf(stderr, "[net] ranked seats: this PC (member %u, rollback slot %u of the plan) is in place %u of the builder records %s: sent to the other PCs\n",
                 (unsigned)s.member, (unsigned)s.plan_slot, (unsigned)s.record + 1, jseat::records_text(rv).c_str());
}
std::string seat_list(const jseat::Seats& ss, int n)   // "slot 0: member 1 place 1, slot 1: -, ..." for the log block
{
    std::string t;
    for (int i = 0; i < n && i < 4; i++)
        t += (i ? ", " : "") + std::string("slot ") + std::to_string(i) + ": " +
             ((ss.have >> i & 1) ? "member " + std::to_string((unsigned)ss.s[i].member) + " place " + std::to_string((unsigned)ss.s[i].record + 1) : std::string("-"));
    return t;
}
// At the session start: waits (the game thread holds; at most jseat::kWaitMs) for the seat of every slot, decides and, agreed, remaps g.plan. "" = agreed;
// else the on-screen refusal (starts "Rollback off"): the session is refused and the handshake Cancel ends the match on every PC (the game's own netcode plays).
std::string seat_agree()
{
    const int n = (int)g.plan.total_players;
    const uint8_t old_slot = g.plan.local_first;
    const uint64_t t0 = GetTickCount64();
    jseat::Verdict v = jseat::Verdict::Wait; jseat::Map mp; std::string why; jseat::Seats seen; jsp4::RoomView rv; uint16_t me = 0;
    bool own = false, rd = false, fits = true;
    for (;;) {
        seat_prepare();
        if (!rd) rd = seat_read(&rv, &me);
        {
            std::lock_guard<std::mutex> lk(g.pump.mutex());
            own = g_seat.own_ready;
            if (own && rd) v = jseat::decide(g_seat.got, n, rv, &mp, &why);
            seen = g_seat.got;
            const bool last = v != jseat::Verdict::Wait || GetTickCount64() - t0 >= jseat::kWaitMs;
            if (last) g_seat.decided = true;   // later seats of this match are ignored
            if (v == jseat::Verdict::Agreed) fits = jseat::apply(g.plan, mp);   // under the pump mutex: the pump thread reads g.plan.remotes
            if (last) break;
        }
        Sleep(5);
    }
    std::fprintf(stderr, "[net] ranked seats, match %u, %u ms at the fight start: this PC member %u, rollback slot %u of the plan; builder records here %s; seats: %s\n",
                 (unsigned)g.match_k, (unsigned)(GetTickCount64() - t0), (unsigned)me, (unsigned)old_slot, rd ? jseat::records_text(rv).c_str() : "not readable", seat_list(seen, n).c_str());
    if (v == jseat::Verdict::Agreed && fits) {
        std::fprintf(stderr, "[net] ranked seats: AGREED: %s; %s (this PC: rollback slot %u -> %u)\n", jseat::map_text(mp, n, seen).c_str(),
                     mp.identity(n) ? "the plan already had the builder's places, nothing moves" : "the rollback slots now follow the builder's records on every PC",
                     (unsigned)old_slot, (unsigned)g.plan.local_first);
        return std::string();
    }
    std::string r;
    if (v == jseat::Verdict::Agreed) r = jseat::refuse_text("the plan does not have one player per PC");
    else if (v == jseat::Verdict::Refuse) r = jseat::refuse_text(why);
    else if (!rd || !own) { jseat::Seat s; r = jseat::refuse_text(std::string("this PC's own seat: ") + (rd ? jseat::own_text(jseat::own_seat(rv, me, n, old_slot, &s)) : "the room records are not readable")); }
    else r = jseat::wait_text(seen.have, n);
    std::fprintf(stderr, "[net] ranked seats: REFUSED on this PC: %s\n", r.c_str());
    return r;
}
void start_session(ppu_context* c)
{
    load_feed();   // TEST: a recorded fight drives the local player (JSP_ROLLBACK_INPUTS; nothing without it)
    (void)c;
    jpsm::Values vals;
    { std::lock_guard<std::mutex> lk(g.pump.mutex()); vals = g.host ? g.mh->manifest().values : g.mc->manifest().values; }
    g.base = g.done_now;
    jsp_snapshot_ext_set_budget_ms(kGateBudgetMs);   // gate time between two session updates; the network is polled while the gate waits, so the grace window is not the limit
    jsp_snapshot_ext_set_idle_hook([] { g.sess.poll(); });
    SessionConfig cfg;
    cfg.max_prediction = (uint8_t)kMaxPrediction; cfg.ring_depth = kRingDepth;
    // The start delay: the manifest's (both peers agree on it), or with the rematch carry what the last match on this link settled on (per peer: GekkoNet
    // stamps every input with its frame, so the peers need not start alike; see adapt_delay).
    const int man_delay = (int)vals.v[static_cast<size_t>(jpsm::Id::InputDelay)];
    g_ad_man_delay = man_delay;
    adapt_settings();
    int start_delay = man_delay;
    if (!g.bench && g_ad_on > 0 && g_ad_carry_on) {
        const uint64_t lk = link_key();
        start_delay = jpdr::carry_start(g_ad_carry, lk, man_delay, multi_peer() ? g_ad_pm : g_ad_p);   // 4-player: the 3-4 player range
        if (lk && g_ad_carry.link == lk)   // one line per session on a link that already ran a match
            std::fprintf(stderr, "[net] input delay starts at %d ticks (%s; manifest %d; JSP_INPUT_DELAY_AUTO_CARRY=0 turns it off)\n", start_delay,
                         g_ad_carry.delay < 0 ? "the manifest's: the last match on this link ran under 20 s"
                         : g_ad_carry.man != man_delay ? "the manifest's: the host's InputDelay changed since the last match"
                         : "carried: the last match on this link settled there", man_delay);
    }
    cfg.local_delay.assign(g.plan.local_count, (uint8_t)start_delay);
    g.bv.delay = start_delay;   // status badge: this PC's input delay (adapt_delay keeps it current)
    cfg.disconnect_timeout_ms = vals.v[static_cast<size_t>(jpsm::Id::GraceSeconds)] * 1000u;                          // the grace window = the disconnect timeout
    { char ls[8] = {}; const char* lv = gated_get("JSP_ROLLBACK_LIMITED_SAVING", ls, sizeof ls); cfg.limited_saving = lv && lv[0] == '1';   // TEST (A/B, both PCs alike): GekkoNet sparse saving (SessionConfig::limited_saving)
      if (cfg.limited_saving) std::fprintf(stderr, "[net] TEST: sparse saving on (JSP_ROLLBACK_LIMITED_SAVING=1)\n"); }
    { char rb[16] = {}; g.record = jsp_setting_get("JSP_ROLLBACK_RECORD", rb, sizeof rb) && rb[0] && rb[0] != '0'; }   // ENHANCEMENT (replays): see save_replay
    if (g.record) { cfg.record = true; cfg.record_user_data = replay_user_data(vals); }
    std::string why;
    g.sess.stop(); g.ended_ms = 0;   // ENHANCEMENT (lobby): a previous match's lingering session goes (no-op for the first match)
    // ENHANCEMENT (native fight takeover, jsp_net_native_fight.h): in the game's OWN online fight the rollback session replaces the game's fight netcode.
    // The battle slot the game gave this PC (host 0, join 1) must be the rollback slot (plan.local_first), or each PC would drive the other's fighter.
    // Not adjusted here: the two plans must agree, so a mismatch refuses the session on this side (and the handshake Cancel tells the other one).
    const bool native_online = jsp_native_fight_online() == 1;
    unsigned humans = 0;   // ENHANCEMENT (4-player online): the fight's human records (3-4 players); 0 = the native pad-take rule (2 players, unchanged)
    // FIX (test10 friends, native rooms 54 and 58: a link opened for 2 players met a fight of 3 humans; the ownership check refused it, the match was cancelled,
    // re-armed into the same fight and refused again, 5 times, then the link closed): the fight's human count against the plan's player count comes first.
    // A different count is not a slot mix-up that a retry could fix: this session is refused once with a plain reason, no match is re-armed into this fight
    // (native_maintain holds while replan_next is set), and after the fight the link is planned again for the room's count (native_poll), or, with more
    // humans than JSP_ROLLBACK_MAX_PLAYERS allows, the room has no rollback link until it is back in range. Only a fight the ownership map below would refuse
    // anyway is refused here (it needs exactly the plan's seats as humans), so a 2-player fight that starts today still starts.
    if (native_online && !test_bots()) {
        jsp4::RoomView rv, rv2; uint16_t me = 0; uint8_t com[4] = {1, 1, 1, 1}, com2[4] = {1, 1, 1, 1};
        // a racy read of the room records (jsp_native_fight.h): two readings must agree, else the ownership map below decides as before
        if (jsp_native_room_read(rv.member, com, &me) && jsp_native_room_read(rv2.member, com2, &me)) {
            for (int i = 0; i < 4; i++) { rv.com[i] = com[i] != 0; rv2.com[i] = com2[i] != 0; }
            const int nh = jsp4::popcount4(jsp4::human_mask(rv)), np = (int)g.plan.total_players, mp = max_players();
            if (nh > 0 && nh != np && jsp4::human_mask(rv) == jsp4::human_mask(rv2)) {
                std::fprintf(stderr, "[net] fight has %d human players, the rollback link was planned for %d (JSP_ROLLBACK_MAX_PLAYERS %d): no rollback for this fight, %s\n",
                             nh, np, mp, nh <= mp ? "the link is planned again after it" : "and none in this room while it has more players than that");
                why = jsp4::count_text(nh, np, mp);
                g_nat_replan_next(true);
            }
        }
    }
    // FIX (test17, Ranked 2 vs 2 on rollback): a ranked 3-4 player link takes the builder's places, agreed by every PC, before the slot check below
    if (native_online && why.empty() && !test_bots() && jseat::applies(g_rk.link, (int)g.plan.total_players)) why = seat_agree();
    if (native_online && why.empty()) {
        const int slot = jsp_native_fight_slot();
        if (slot != (int)g.plan.local_first)   // with 3-4 players the claims made them equal (HELO claim = room record index); a mismatch means the records moved
            why = "the game's battle slot (" + std::to_string(slot) + ") is not the rollback slot (" + std::to_string((int)g.plan.local_first) + ")" +
                  (g.plan.total_players > 2 ? std::string(": the room's places changed; planning again for the next fight") : std::string(": the native room owner must host"));
        if (!why.empty() && g.plan.total_players > 2) g_nat_replan_next();   // FIX (review): re-planned from the records this fight filled (native_poll)
        else if (g.plan.total_players > 2) {
            // battle slot s = GekkoNet slot s for every human record; a human record outside the plan's slots would read a pad nobody serves
            jsp4::RoomView rv; uint16_t me = 0; uint8_t com[4] = {1, 1, 1, 1};
            if (jsp_native_room_read(rv.member, com, &me)) for (int i = 0; i < 4; i++) rv.com[i] = com[i] != 0;
            humans = jsp4::human_mask(rv);
            // FIX (review R2): records with a gap (e.g. 0, 1, 3 after a leave) or outside the plan's slots: GekkoNet slot s must be room record s, so no plan of
            // these players can serve them. Refused once per fight with a plain line, and (replan_next) no match is re-armed into this fight and no failure is
            // counted, so it never runs into the 5-bad-matches give-up; after the fight the link is planned again from the room (the game may repack the places).
            if (!humans || (humans & ~((1u << g.plan.total_players) - 1u))) {
                std::fprintf(stderr, "[net] the room's human records (mask %u) do not fit the %u rollback slots: no rollback for this fight, the link is planned again after it\n",
                             humans, (unsigned)g.plan.total_players);
                why = jsp4::gap_text(humans);
                g_nat_replan_next();
            }
        }
        // ENHANCEMENT (test14, online 1 vs 1; FIX review 1, required): this PC's build against the other PC's report of the same match. Different, or a
        // 1 vs 1 build the other PC did not confirm: refused here, and the handshake Cancel below refuses it on the other PC too.
        if (why.empty()) {
            bool open = false, have = false; jsp1::Mode own = jsp_native_1v1_built(nullptr) ? jsp1::ONE : jsp1::TWO, peer = jsp1::TWO;
            { std::lock_guard<std::mutex> lk(g.pump.mutex()); open = g_one.is_open(); if (open) { jsp1::Mode o; if (g_one.own_built(g.match_k, &o)) own = o; have = g_one.peer_built(g.match_k, &peer); g_one.mark_started(); } }
            if (open) {
                const char* r = jsp1::start_check(own, have, peer);
                std::fprintf(stderr, "[net] 1v1 check, match %u: built %s here, %s there: %s\n", (unsigned)g.match_k, jsp1::mode_text(own), have ? jsp1::mode_text(peer) : "no report", r ? "REFUSED" : "ok");
                if (r) why = r;
            }
        }
        // FIX (swapped controls, testers on 0.7.0-test1): the builder numbers the fighters' net slots in team placement order, not record order, so each
        // net slot is mapped to its owner's rollback slot (room record) for the pad take, and this PC's own fighter must come out on this PC's slot.
        if (why.empty()) {
            char om[600] = {};
            // FIX (review of PR 248): the room's humans and the fighters must be exactly the plan's rollback seats (no missing, extra or stale member)
            const int ok = jsp_native_fight_map((int)g.plan.local_first, jspo::plan_seats((int)g.plan.total_players), om, sizeof om);   // = (1 << total_players) - 1; after a Select character too
            std::fprintf(stderr, "[net] ownership: %s\n", om);
            if (!ok) why = "this PC's fighter is not the one its pad would drive (the game's fighter slots do not match the rollback slots)";
            else if (g_rk.link) rk_read_teams();   // FIX (test15 review round 2, R2-M1): the teams a ranked peer loss is judged by (jrk::gone_other_team)
        }
    }
    jsp_native_fight_set_humans(humans);
    if (!why.empty()) { std::lock_guard<std::mutex> lk(g.pump.mutex()); g_one.mark_started(); }   // FIX (review 2, 4): no build report after a start, refused or not
    if (why.empty()) {   // FIX (review of PR 248): 3 vs 3 is refused (jsp_net_team_rule.h: its in-fight hooks are not rollback-safe); an unreadable team size goes on, logged
        const jptr::Teams tm = jptr::classify([](uint32_t ea) { return vm_read32(ea); });
        if (tm == jptr::Teams::ThreeVsThree) why = jptr::kRefusal;
        // FIX (test15 review L8): a ranked link refuses an unreadable team size (3 vs 3 must stay on the game's own netcode); other links go on as before
        else if (tm == jptr::Teams::Unknown && g_rk.link && g_rk.lp.confirmed_end) why = "Rollback off for this ranked fight: the team size could not be read (3 vs 3 plays on the game's netcode).";
        else if (tm == jptr::Teams::Unknown) std::fprintf(stderr, "[net] team size: the battle world is not readable at the session start; assumed 2 vs 2\n");
    }
    if (why.empty()) {
        if (!jsp_snapshot_ext_active()) why = "the snapshot ring is not active (JSP_SNAPSHOT_EXT/WW did not start)";
        else if (!g.sess.start(g.mux, g.plan, cfg)) why = "session refused: " + g.sess.error();
    }
    if (!why.empty()) {   // a refusal becomes a handshake Cancel with a reason, so the other side learns why (and the layer is removed on both)
        { std::lock_guard<std::mutex> lk(g.pump.mutex()); if (g.host) g.mh->cancel(jpsm::Reason::SessionRefused); else g.mc->abort(jpsm::Reason::SessionRefused); }
        end_with(why.rfind("Rollback off", 0) == 0 ? why : std::string("Rollback session could not start: ") + why);   // (the handshake Cancel above already told the other side)
        return;
    }
    // TEST ONLY (two copies on one PC): JSP_NET_LINK="delay_ms,jitter_ms,loss_permille" impairs every datagram this copy sends from here on (the plan
    // exchange before it is not impaired), so a loopback match sees a real link's latency. Unset: nothing changes. Logged, so a run says it was impaired.
    char lb[64] = {};
    if (const char* le = gated_get("JSP_NET_LINK", lb, sizeof lb); le && *le) {
        LinkModel lm; unsigned d = 0, j = 0, l = 0;
        std::sscanf(le, "%u,%u,%u", &d, &j, &l);
        lm.delay_ms = d; lm.jitter_ms = j; lm.loss_permille = l > 1000 ? 1000 : l; lm.seed = g.host ? 11 : 12;
        g.mux.set_link_model(lm);
        std::fprintf(stderr, "[net] TEST link impairment on this copy's sends: delay %u ms + jitter 0..%u ms, loss %u per mille\n", d, j, lm.loss_permille);
    }
    if (native_online && g_rk.link && g_rk.lp.arm_at_sync) {   // ENHANCEMENT (test14, Ranked Match): armed by GameGlue::commit at the first save (every remote connected)
        g_rk.arm_pending = true;
        std::fprintf(stderr, "[net] ranked: the native takeover arms at the session's first save, once the other PC's session is connected (until then the game's own netcode is untouched)\n");
    } else if (native_online) {   // ENHANCEMENT (native fight takeover): before the stepper and the session's first save (arm writes guest words that must be in it)
        if (!jsp_native_fight_arm(1)) {   // no share pad object: the game's own netcode would still run under the rollback
            g.sess.abort("the game's online fight could not be taken over");
            { std::lock_guard<std::mutex> lk(g.pump.mutex()); if (g.host) g.mh->cancel(jpsm::Reason::SessionRefused); else g.mc->abort(jpsm::Reason::SessionRefused); }
            end_with("Rollback session could not start: the game's online fight could not be taken over (no share pad)");
            return;
        }
        std::fprintf(stderr, "[net] native fight taken over: the game's online fight runs on the rollback session (battle slot %d = rollback slot %u)\n", jsp_native_fight_slot(), (unsigned)g.plan.local_first);
    }
    // FIX (review of PR 248): the battle setup table 0x009540E4 is Free Battle's; a native online fight never reads it (jsp_fight_hash.cpp says where that
    // was checked), so it leaves this session's checksum before the first save instead of being cleared. Both PCs run the same mode (the slot and map checks).
    jsp_fight_hash_native_online(native_online ? 1 : 0);
    g.stepper.begin(g.done_now, kRingDepth);
    g.stepper.table().set_mask((1u << g.plan.total_players) - 1);
    jsp_stepper_net_enable(&g.stepper.table());
    g.glue.reset(new Glue(g.sess, g.stepper, g_game_glue));
    {   // ENHANCEMENT (rollback latency, JSP_ROLLBACK_SKIP_FINAL=1): saves GekkoNet can never load again take no snapshot (jsp_net_glue.h); each PC decides alone
        char sf[8] = {}; const bool on = jsp_setting_get("JSP_ROLLBACK_SKIP_FINAL", sf, sizeof sf) && sf[0] == '1';
        g.glue->set_skip_final(on);
        if (on) std::fprintf(stderr, "[net] saves of final frames take no snapshot (JSP_ROLLBACK_SKIP_FINAL=1)\n");
    }
    { std::lock_guard<std::mutex> lk(g.pump.mutex()); if (g.host) g.mh->handover(); else g.mc->handover(); }   // the rollback session owns liveness from here
    g.fight_seen = false; g.hud_mark = 0;
    g_ghost_net = !g.bench && jsp_ghost_net_on && jsp_ghost_net_on();   // ENHANCEMENT (ghost, online): JSP_GHOST_RECORD=1 + JSP_GHOST_RECORD_ONLINE=1, read only
    if (g_ghost_net) {
        std::string pn; { std::lock_guard<std::mutex> lk(g.pump.mutex()); if (g.rrz) pn = g.rrz->peer_name(); }
        jsp_ghost_net_begin((int)g.plan.local_first, (int)g.plan.total_players, pn.c_str());
    }
    g.stall_told = false;   // FIX (review of the upstream merge): the stall's handshake Cancel, per match
    g_ko_track = 1;   // ENHANCEMENT (online match end): the KO counters are found even with the default KO count (jsp_fight_ko_winner, GameGlue::confirmed)
    rk_hold(true);   // ENHANCEMENT (test14): from the session's first tick no score upload leaves this PC until the session ended (patch 7960)
    g.phase = Phase::Running; g.last_run_ms = GetTickCount64(); g.started_ms = g.last_run_ms;
    log("session started", std::string(start_at_anchor() ? "at the camera anchor, " : "at the fight scene, ") + "base tick " + std::to_string(g.done_now) + " slots " + std::to_string(g.plan.local_first) + " of " + std::to_string(g.plan.total_players));
    task_watch_start();   // DIAGNOSTIC (JSP_NET_TASK_WATCH=1)
    report_start();
    audio_lock_start();
    jsp_stepper_lockstep_start(g.sess.host_abort_handle());   // FIX (rollback determinism): 2 vblanks per flip in the live ticks too (jsp_stepper.cpp); the frame clock's failure goes to this session's keepalive worker
    guest_clock_start();
    regs_prime();   // FIX (test16 review): the register hold's settings, read before any hold (also when the sound barrier is off)
    cri_lock_start();
    nullcall_start();   // FIX (test13): the NULL-call loop guard (JSP_NET_NULLCALL_GUARD)
    loader_start();     // STRUCTURAL (test13): the loader boundary wait (FIX test16: on unless JSP_NET_LOADER_WAIT=0)
    jsp_sound_preload_fight_start();   // FIX (test8 sound-barrier hitches): logs how much of the sound archive is still in RAM, reads the rest again
    show("Connecting to opponent...");
}

// ENHANCEMENT (rollback bench): the first fight tick starts a local stress session instead of a peer session. One local player (slot 0, physical port 0) is fed through
// the table, so the opponent must be the CPU: a second human pad would be read live on a re-run and give a different tick. Same stepper, glue and snapshot ring as a match.
void start_bench()
{
    g.base = g.done_now;
    jsp_snapshot_ext_set_budget_ms(kGateBudgetMs);
    SessionConfig cfg;
    cfg.max_prediction = (uint8_t)kMaxPrediction; cfg.ring_depth = kRingDepth;
    // ENHANCEMENT (replays): JSP_ROLLBACK_RECORD=1 records the bench fight's inputs (no checksums in a stress session), written every 10 s and at the end
    { char rb[16] = {}; g.record = jsp_setting_get("JSP_ROLLBACK_RECORD", rb, sizeof rb) && rb[0] && rb[0] != '0'; }
    if (g.record) { cfg.record = true; cfg.record_copy_every = 30; cfg.record_user_data = replay_user_data(jpsm::defaults()); }
    std::string why;
    g.sess.stop(); g.ended_ms = 0;   // ENHANCEMENT (lobby): no-op for the first run
    if (!jsp_snapshot_ext_active()) why = "the snapshot ring is not active (JSP_SNAPSHOT_EXT/WW did not start)";
    else if (!g.sess.start_stress(1, (uint32_t)g.bench, cfg)) why = "session refused: " + g.sess.error();
    if (!why.empty()) { end_with("Rollback bench could not start: " + why); return; }
    g.plan = g.sess.plan();
    g.stepper.begin(g.done_now, kRingDepth);
    g.stepper.table().set_mask(1u);
    jsp_stepper_net_enable(&g.stepper.table());
    g.glue.reset(new Glue(g.sess, g.stepper, g_game_glue));
    g.phase = Phase::Running; g.last_run_ms = GetTickCount64(); g.started_ms = g.last_run_ms;
    g.bs = State::Bench(); g.bs_total = State::Bench(); g.bs.win_ms = g.started_ms;
    log("bench started", "rolling back " + std::to_string(g.bench) + " ticks on every tick from base tick " + std::to_string(g.done_now) + " (F9 held: end)");
    show("Rollback bench: " + std::to_string(g.bench) + " ticks re-run every tick");
}
// Called at the top of every Running boundary: the time since the previous boundary is the cost of the iteration that just ended, filed by what it ran.
void bench_iteration()
{
    const int64_t now = qpc_now();
    if (g.bs.last_qpc && g.bs.last_kind >= 0) {
        const double ms = qpc_ms(g.bs.last_qpc, now);
        (g.bs.last_kind == 1 ? g.bs.live : g.bs.last_kind == 2 ? g.bs.rerun : g.bs.idle).add(ms);
    }
    g.bs.last_qpc = now;
    const uint64_t t = GetTickCount64();
    if (t - g.bs.win_ms >= 10000) {
        bench_line("window", g.bs, (double)(t - g.bs.win_ms) / 1000.0);
        bench_phase_line(g.bs);
        save_replay(false);   // ENHANCEMENT (replays): the bench is usually ended by closing the game, so keep the file current
        bench_merge(g.bs_total.live, g.bs.live); bench_merge(g.bs_total.rerun, g.bs.rerun); bench_merge(g.bs_total.idle, g.bs.idle);
        bench_merge(g.bs_total.save, g.bs.save); bench_merge(g.bs_total.restore, g.bs.restore);
        g.bs_total.desyncs += g.bs.desyncs; if (g.bs_total.first_desync < 0) g.bs_total.first_desync = g.bs.first_desync;
        const int64_t q = g.bs.last_qpc; const int k = g.bs.last_kind;
        g.bs = State::Bench(); g.bs.win_ms = t; g.bs.last_qpc = q; g.bs.last_kind = k;
    }
}

// The cancel / end-match key is F9 (Esc quits the game: patch 2500). Held for 1.5 s while a match runs; a press while waiting.
bool window_focused() { DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid); return pid == GetCurrentProcessId(); }
bool cancel_key() { return window_focused() && (GetAsyncKeyState(VK_F9) & 0x8000) != 0; }
void ui_and_cancel()
{
    const Phase ph = g.phase;
    if (ph == Phase::Handshake || ph == Phase::Armed) {
        // FIX (tester video: an F9 tap at fight start cancelled rollback): F9 must be held 1.5 s here too, as in a running match (jpno::cancel_held)
        const bool held = jpno::cancel_held(cancel_key(), GetTickCount64(), g.cancel_since);
        std::lock_guard<std::mutex> lk(g.pump.mutex());
        if (g.host) {
            if (held && g.plan_ready) { std::fprintf(stderr, "[net] F9 held 1.5 s: the player cancelled rollback (host)\n"); g.mh->cancel(); g.phase = Phase::Ended; set_text("Rollback cancelled (F9 held): local settings restored"); show(take_text()); return; }
            if (ph == Phase::Handshake && g.plan_ready) { show("Waiting for client... (hold F9 to cancel)"); return; }   // only until Start
        } else if (g.plan_ready) {
            const auto hw = g.mc->host_wait(now_ms());
            const jpsm::State st = g.mc->state();
            if (held) { std::fprintf(stderr, "[net] F9 held 1.5 s: the player left the rollback session (client)\n"); g.mc->leave(); g.phase = Phase::Ended; set_text("Left the rollback session (F9 held): local settings restored"); show(take_text()); return; }
            if (g.mc->applied() && g.ev.active()) {
                if (!g.settings_shown_ms) g.settings_shown_ms = GetTickCount64();
                if (GetTickCount64() - g.settings_shown_ms < 6000) { show("Settings received: controlled by host"); return; }
            }
            if (hw.waiting && st != jpsm::State::Started) { show("Waiting for host... (" + std::to_string(hw.waited_ms / 1000) + " s, hold F9 to cancel)"); return; }
        }
        if (ph == Phase::Armed) show("");
    }
    if (ph == Phase::Ended) { const std::string t = take_text(); if (!t.empty()) show(t); }
}

// DIAGNOSTIC (loading, JSP_NET_LOAD_DIAG=1): while the fight loads, one line per boundary: the tick, the game's task count and the HLE marker of threads 10-17
// (the CRI servers and its polling thread: kind 0 = running guest code, else the HLE call it is inside and the call site). Racy reads, log only.
extern "C" void ps3_hle_thread_census(uint32_t* kind, uint32_t* id, uint32_t* obj, uint32_t* lr, uint8_t* alive, uint8_t* unreliable, uint32_t* overflows, uint32_t* unbalanced);
void load_diag()
{
    static const bool on = [] { char b[8] = {}; return jsp_setting_get("JSP_NET_LOAD_DIAG", b, sizeof b) && b[0] == '1'; }();
    if (!on) return;
    static uint32_t kind[65], id[65], obj[65], lr[65]; static uint8_t alive[65], unrel[65]; uint32_t ov = 0, ub = 0;
    ps3_hle_thread_census(kind, id, obj, lr, alive, unrel, &ov, &ub);
    char line[600]; int n = std::snprintf(line, sizeof line, "[load] tick=%u tasks=%02x rep=%d", g.done_now, vm_read32(0x0094DEC4u), g.stepper.replaying() ? 1 : 0);
    for (int t = 4; t <= 20 && n < (int)sizeof line - 40; t++)
        if (alive[t]) n += std::snprintf(line + n, sizeof line - n, " %d:%x:%x", t, kind[t], lr[t]);
    std::fprintf(stderr, "%s\n", line);
}
// ENHANCEMENT (native-room pairing / same-link rematch): main-thread steps of the boundary, defined after the connection code (below conn_close).
void native_poll();
void match_poll();
// ENHANCEMENT (layout B): what redraw() skipped while the online menus held the layer, or what they wiped when they let it go, drawn again
void menu_yield_poll() { if (g_menu_yield.load() && !(jsp_online_menu_overlay_held && jsp_online_menu_overlay_held())) { g_menu_yield = false; redraw(); } }
void pick_frame();   // ENHANCEMENT (post-game / pick)
// Boundaries in a row without a fight HUD draw (g_hud_calls unchanged): the fight scene is not on screen. Main thread.
uint32_t g_hud_last = 0, g_hud_idle = 0;
constexpr uint32_t kHudIdleFrames = 45;   // about 1.5 s: never (re)open a link or let a re-armed match anchor while a fight is drawn
constexpr uint64_t kSyncDeadlineMs = 45000;   // FIX (a peer that never reaches the fight): the session must synchronize this long after it started on this PC
// ---- the boundary: BeginFrame entry, once per main-loop iteration ------------------------------------------------------------------------------------------------
// DIAGNOSTIC (re-run stalls, jsp_stepper.cpp): the game's frame-pacing vblank counter *(*(TOC - 0x4A80)) (func_006507DC waits until it is >= N, then zeroes
// it). The TOC is r2 at BeginFrame. Read by the frame clock thread for a log line only (a racy read of guest memory); -1 = not known yet.
std::atomic<uint32_t> g_toc{0};
extern "C" int32_t jsp_net_vblank_counter(void)
{
    const uint32_t toc = g_toc.load(std::memory_order_relaxed);
    if (toc < 0x10000u) return -1;
    const uint32_t p = vm_read32(toc - 0x4A80u);
    return (p >= 0x10000u && p < 0xC0000000u) ? (int32_t)vm_read32(p) : -1;
}
struct MainStage { MainStage() { g_jsp_main_stage = 1; } ~MainStage() { g_jsp_main_stage = 0; } };   // 1 = in the boundary; 0 = back in guest code
// DIAGNOSTIC (per-hitch line, jsp_hitch.h): one boundary's stage times, filed into the current gap. Armed at the perf point (hitch_frame: a synchronized
// session after the fight HUD); the destructor (every way out of the boundary) files them and starts the guest stretch. The stage times are differences of
// the running totals the end-of-match lines already keep (hold, audio lock, file barrier, sound server) and of jsp_snapshot.cpp's snapshot sums.
extern "C" void jsp_stepper_hitch_take(jph::Clock* out);   // jsp_stepper.cpp: the frame clock's view of the gap that ended (the next one starts empty)
extern "C" volatile uint32_t g_jsp_main_tid;               // jsp_stepper.cpp: the guest id of the main thread, for its late-flip sample
extern "C" void jsp_snapshot_ext_cost_sum(double* real_ms, double* gate_ms, uint32_t* ops);   // jsp_snapshot.cpp: running sums of every commit / rollback
struct HitchScope {
    int64_t in; bool armed = false, rerun = false; double session = 0;
    double hold_updates = 0;   // the hold loop's own session updates (and the save or restore they call): session, not hold (review of diag/hitch, S3)
    double hold0, audio0, fs0, cri0, snap0 = 0, gate0 = 0; uint32_t ops0 = 0;
    HitchScope() : in(0), hold0(g_hold_ms), audio0(g_audio_wait_ms), fs0(g_fs_wait_ms), cri0(g_cri_wait_ms) { if (hitch_on()) { in = qpc_now(); jsp_snapshot_ext_cost_sum(&snap0, &gate0, &ops0); } }
    ~HitchScope()
    {
        if (!armed || !perf_on()) return;   // not armed, or the match ended in this boundary (reset_match ran)
        const int64_t out = qpc_now();
        double sn = 0, gt = 0; uint32_t ops = 0; jsp_snapshot_ext_cost_sum(&sn, &gt, &ops);
        jph::add_boundary(g_hz.gap, session + hold_updates, sn - snap0, gt - gate0, ops - ops0, g_hold_ms - hold0 - hold_updates, g_audio_wait_ms - audio0,
                          g_fs_wait_ms - fs0, g_cri_wait_ms - cri0, qpc_ms(in, out));
        g_hz_exit = out; g_hz_after_rerun = rerun;
    }
};
// At the perf point, before jpperf::on_frame: the guest stretch since the last boundary joins the gap; a presented frame closes it, with one line if it was
// a hitch (jph::close_gap: over 50 ms, the first kMaxLines of the match).
void hitch_frame(HitchScope& hz, double pn)
{
    if (!hitch_on()) return;   // JSP_HITCH_DIAG=0: never armed, nothing timed or written
    hz.armed = true;
    if (g.ctx) g_jsp_main_tid = (uint32_t)g.ctx->thread_id;
    if (g_hz_exit) jph::add_guest(g_hz.gap, qpc_ms(g_hz_exit, hz.in), g_hz_after_rerun);
    g_hz_exit = 0;
    const int64_t now = qpc_now();   // FIX (review of diag/hitch, S2): this boundary up to here (native / match poll, the tick state, the watches) ends the gap
    jph::add_pre(g_hz.gap, qpc_ms(hz.in, now)); hz.in = now;   // that is about to close; the destructor files only the rest into the next one
    if (g.was_replaying) return;   // this iteration presents nothing (jpperf::on_frame: not shown): the gap goes on
    jph::Clock ck; jsp_stepper_hitch_take(&ck);
    if (g_perf.last_frame < 0) { g_hz.gap = jph::Gap(); return; }   // the first presented frame of the match: nothing before it to measure
    const std::string line = jph::close_gap(g_hz, pn - g_perf.last_frame, g.done_now - g.base, ck);
    if (!line.empty()) std::fputs(line.c_str(), stderr);
}
void boundary(ppu_context* c)
{
    g_toc.store((uint32_t)c->gpr[2], std::memory_order_relaxed);
    const MainStage stage_mark;
    HitchScope hz;   // DIAGNOSTIC (per-hitch line): armed at the perf point below
    { const uint32_t hc = g_hud_calls; if (hc != g_hud_last) { g_hud_last = hc; g_hud_idle = 0; } else if (g_hud_idle < 0x7FFFFFFFu) g_hud_idle++; }
    g_fight_drawn.store(g_hud_idle < kHudIdleFrames, std::memory_order_relaxed);   // ENHANCEMENT (test14): for the client's Ack flag and the ranked host's decision
    if (!g.bench) { menu_yield_poll(); native_poll(); match_poll(); pick_frame(); }   // may open, close or re-arm the link: the phase is read below
    JspTickState ts; jsp_fight_hash_get_state(&ts);
    g.ctx = c; g.done_now = ts.done;
    g_wp_tick.store(ts.done);
    g_vc_reads = 0;   // FIX (game clock): the reads of the tick about to run start at its time
    task_watch_flush();
    if (g.fight_seen && g.phase == Phase::Running) cam_watch_maybe(g.hud_tick);
    Phase ph = g.phase;
    if (g.ended_ms && GetTickCount64() - g.ended_ms > kLingerMs) { g.sess.stop(); g.ended_ms = 0; }   // ENHANCEMENT (lobby): the ended match's session goes after its linger
    if (ph == Phase::Off) return;
    if (g.m2_ended.load() && ph != Phase::Ended) {   // a Cancel / failure of the settings layer while waiting, armed or in the match: the match ends on this side too
        std::string t; bool quiet = false; { std::lock_guard<std::mutex> lk(g.txt_mu); t = g.m2_text; quiet = g.m2_quiet; }
        if (ph == Phase::Running) g.sess.abort("settings layer ended: " + t);
        end_with(t, quiet); return;
    }
    if (ph == Phase::Handshake && g.m2_started.load()) { g.phase = Phase::Armed; ph = Phase::Armed; log("phase", "armed (settings agreed, waiting for the first fight tick)"); }
    if (ph == Phase::Armed && g_rk.link) seat_prepare();   // FIX (test17, Ranked 2 vs 2): this PC's seat as soon as the builder filled the records
    // ENHANCEMENT (same-link rematch): a match re-armed after a fight waits until that fight is off the screen, then forgets it (the hash anchored again on the ended
    // fight's scene would freeze the next fight's count), so the session starts at the NEXT fight's anchor. jsp_net_match_begin releases it at once.
    if (ph == Phase::Armed && g.fresh_gate) {
        if (g_hud_idle < kHudIdleFrames) { ui_and_cancel(); return; }
        g.fresh_gate = false; jsp_fight_hash_reset_fight(); g.hud_seen = 0; g.hud_seen_set = false;
        log("rematch", "the last fight is gone: the next fight starts match " + std::to_string(g.match_k));
        return;   // ts was read before the reset
    }
    // done >= 1 already implies the camera anchor (g_done counts only after it is set; the hash tap needs the cameras), so tick `done` has a raw hash. ts.anc_set is the PRESS anchor and is never set here.
    // FIX (pre-fight loading desync): a match session starts at the first boundary after the game drew the fight HUD (func_00085CEC, counted by the guest
    // call, not timed), not at the camera anchor. While the fight loads, the game adds a task (count at 0x0094DEC4) when a file read finishes, which is timed
    // by the host: two PCs added the 0x0E -> 0x0F task on different ticks (two-copy tests, every desync seen). The hashed state does not change from tick to
    // tick while loading, so the tick count spent loading does not matter, and the checksum's tick number is session-relative. (The task count is no scene
    // id: it stayed at 0x0D through a whole fight in one test.) JSP_ROLLBACK_START=anchor: the old start (A/B). The bench keeps the anchor start.
    if (ph == Phase::Armed && ts.done >= 1 && !g.bench && !start_at_anchor()) {
        uint32_t& seen = g.hud_seen; bool& seen_set = g.hud_seen_set;   // ENHANCEMENT (lobby): per match (reset_match), so a second session waits for its own fight's HUD
        const uint32_t n = g_hud_calls;
        const bool drawn = seen_set && n != seen;
        seen = n; seen_set = true;
        if (!drawn) { ui_and_cancel(); return; }
    }
    if (ph == Phase::Armed && ts.done >= 1) { if (g.bench) start_bench(); else start_session(c); ph = g.phase; if (ph != Phase::Running) return; }
    else if (ph != Phase::Running) { ui_and_cancel(); return; }
    if (g.bench) bench_iteration();
    if (!g.fight_seen) {   // FIX (loading): the first fight HUD draw since the session started
        const uint32_t n = g_hud_calls;
        if (g.hud_mark == 0) g.hud_mark = n + 1;   // (+1: 0 means unset)
        else if (n + 1 != g.hud_mark) { g.fight_seen = true; g.hud_tick = g.done_now; std::fprintf(stderr, "[net] fight HUD drawn: loading is over (tick %u)\n", g.done_now); }
        load_diag();
    }
    if (jpno::cancel_held(cancel_key(), GetTickCount64(), g.cancel_since)) { g.sess.abort("match ended by the player"); end_with("Match ended"); return; }   // End match: F9 held 1.5 s
    if (g.path_until && GetTickCount64() > g.path_until) { g.path_until = 0; if (g.shown == g.path_line || g.shown == g.left_line) show(""); }   // never blanks a later message (a reconnect or an end line)
    if (perf_on() && g.sess.synced()) {   // ENHANCEMENT (match perf summary): the frame the last iteration presented (none after a replay tick)
        const double pn = perf_now();
        hitch_frame(hz, pn);   // DIAGNOSTIC (per-hitch line): before on_frame moves last_frame
        jpperf::on_frame(g_perf, pn, !g.was_replaying, g.bv.delay);
        if (jpperf::wants_ack(g_perf)) jpperf::on_ack(g_perf, pn, g.sess.stats().acked_frame);
    }
    // FIX (test13, room 34): a guest thread loops on NULL calls (the guest state is broken): end now, the other PCs are told why (the gate gave up on it already)
    if (nullcall_tick()) { g.sess.abort(kNullCallEnd); send_failure_cancel(); end_with(std::string("Match ended: ") + kNullCallEnd); return; }
    loader_iteration_begin();   // FIX (test16 review): one loader-wait budget for this iteration
    if (loader_wait_on() && !g.bench) loader_wait();   // STRUCTURAL (test13; on by default since test16): the saves / restores of this iteration see the loader idle
    const int64_t hz_s0 = hz.armed ? qpc_now() : 0;   // DIAGNOSTIC (per-hitch line): the session part (GekkoNet update, the save or restore it calls, the time-sync stretch)
    const uint64_t u0 = g.glue->updates();
    jsx::Op op = g.glue->iteration(true);   // update is called whenever the stepper has nothing queued (skipping it for pacing stalled both peers in a two-copy test)
    // FIX (time sync, smoothness audit cause 4): GekkoNet's frames-ahead slowdown was a Sleep here, swallowed by the lockstep clock's 33.3 ms hold, so the
    // peer that ran ahead never slowed down (it predicted every tick, saved a snapshot every tick and took every rollback). In a match it now stretches the
    // next lockstep period instead: (frames ahead - 0.5) ms per tick, at most 2 ms (6%), only on the peer that is ahead. Timing only: the vblanks per flip and
    // the inputs do not change, so determinism is untouched. Without the lockstep clock (the bench) the old proportional sleep stays.
    uint32_t audio_stretch_us = 0;   // FIX (choppy fight audio): the stretch the lockstep clock took for the next period, for the audio output (0: none, the bench, clock off)
    if (g.glue->updates() != u0) {
        jsp_snapshot_ext_budget_reset();
        adapt_settings();   // the time-sync switches (read once)
        const float ahead = g.bench ? 0.f : g.sess.frames_ahead();
        const uint32_t us = jpdr::timesync_stretch_us(ahead, g_ts_gain_us, g_ts_max_us);   // FIX (time sync can't follow a slow PC): jsp_net_delay_rule.h
        { const uint64_t tn = GetTickCount64(); if (us >= g_ts_peak_us || tn - g_ts_peak_ms > 1000) { g_ts_peak_us = us; g_ts_peak_ms = tn; } }   // FIX (depth trigger vs a slow peer)
        if (g_test_slow_ms > 0) Sleep((DWORD)g_test_slow_ms);   // TEST (JSP_TEST_SLOW_MS): this copy plays a slow PC (two-copy runs only; default 0)
        if (g.bench || !jsp_stepper_lockstep_stretch_us(us)) { if (const uint32_t ms = g.sess.pace_sleep_ms(33)) Sleep(ms); }
        else audio_stretch_us = us;
    }
    else g.sess.poll();   // replay / regrant / stall iterations: the network is still serviced
    g_ps3_audio_lock_stretch_us = (int)audio_stretch_us;
    if (hz.armed) hz.session = qpc_ms(hz_s0, qpc_now());
    // FIX (rollback determinism: a render-only frame flipped): an iteration where no tick may run still ran the game's frame outside the simulation phases and flipped, and every
    // flip is 2 vblanks the game counts; how many such iterations a PC has depends on its timing. While the session is synchronized, the main thread now waits
    // here (polling, asking the session again every millisecond) for up to 400 ms before a render-only frame is let through (below the 500 ms idle vblank).
    if (op.kind != jsx::OpKind::Run && g.sess.synced() && !g.bench) {
        g_jsp_main_stage = 2;   // DIAGNOSTIC: the hold for a tick (the replay clock is still on here after a replay's last tick)
        const int64_t h0 = qpc_now();
        while (op.kind != jsx::OpKind::Run && qpc_ms(h0, qpc_now()) < 400.0 && !g.sess.failed()) {
            Sleep(1); g.sess.poll();
            if (loader_wait_on()) loader_wait();   // STRUCTURAL (test13; on by default since test16): as before the first iteration
            const uint64_t u1 = g.glue->updates();
            const int64_t hu0 = hz.armed ? qpc_now() : 0;   // DIAGNOSTIC (per-hitch line): the update and any save it calls are session time, not hold
            op = g.glue->iteration(true);
            if (hz.armed) hz.hold_updates += qpc_ms(hu0, qpc_now());
            if (g.glue->updates() != u1) jsp_snapshot_ext_budget_reset();
        }
        g_hold_ms += qpc_ms(h0, qpc_now()); g_holds++; if (op.kind != jsx::OpKind::Run) g_hold_renders++;
        g_jsp_main_stage = 5;
    }
    int events_ff = -1;   // FIX (review of PR 248): GekkoNet's final frame read with the events, under the session lock (the live watermark below)
    std::vector<SessionEvent> evs = g.sess.take_events(&events_ff);
    // FIX (test13, room 38): a Desync in the same batch as a Disconnected (the PC that found the split leaves right after it) is handled first, so this PC names it
    jrg::desync_first(evs, [](const SessionEvent& x) { return x.kind == SessionEventKind::Desync; });
    for (const SessionEvent& e : evs) {
        switch (e.kind) {
        case SessionEventKind::Started: log("gekko session synchronized", ""); if (!g.path_line.empty()) { show(g.path_line); g.path_until = GetTickCount64() + 6000; } else show(""); break;
        case SessionEventKind::Disconnected:   // GekkoNet fires it after the disconnect timeout = the grace window: the match is over
            // ENHANCEMENT (4-player online): one of 3-4 peers left and others remain: every PC feeds the leaver's slot GekkoNet's agreed neutral input from the
            // same frame (disconnect claims), so the match goes on to its normal KO / time with that fighter idle
            {
                unsigned gone = 0; for (unsigned s = 0; s < 4; s++) gone += (g.sess.stats().gone_mask >> s) & 1u;
                if (jsp4::leave_policy(multi_peer(), g.sess.remote_peers_connected(), gone) == jsp4::Leave::GoOn) {
                    g_rk.gone_ok = (int)gone;   // FIX (test15 review M4): the room is expected to hold that many players fewer (jrk::expected_players)
                    std::fprintf(stderr, "[net] player %d (slot %d) left; %u other peer(s) remain: the match goes on, the slot's input is neutral\n", e.handle + 1, e.handle, g.sess.remote_peers_connected());
                    g.left_line = jsp4::left_text(e.handle); show(g.left_line); g.path_until = GetTickCount64() + 6000; break;
                }
                // FIX (review: one cut link in a mesh): a second player gone (or both ends of a cut link dropped by the others' disconnect claims) may mean the PCs no
                // longer agree who is in: end here, on every PC that sees it, instead of simulating different inputs. FIX (review of PR 248, as with 2 players):
                // only a result the live confirmation watermark covers is kept (ko_after_disconnect); a predicted one is not a completed match.
                if (multi_peer()) {
                    if (const int w = ko_after_disconnect()) { g.sess.abort("match over (a player left after the KO)"); std::fprintf(stderr, "[net] match over, not a disconnect\n"); end_with(jkr::disconnect_end_text(w), true); return; }
                    std::fprintf(stderr, "[net] player %d (slot %d) gone too (%u slots gone, %u peers connected): the match ends, the PCs may no longer agree who is in\n", e.handle + 1, e.handle, gone, g.sess.remote_peers_connected());
                    g.sess.abort("connection lost"); end_with("Connection lost"); return;
                }
            }
            { std::string why; if (m2_cancelled_within(300, &why)) { g.sess.abort(why); end_with(why); return; } }   // the peer's handshake Cancel (a local failure there) names the reason
            // FIX (a missed KO): a KO was already recorded here: the other PC ended its match on it and its session went; this is a normal end, not a failure.
            // FIX (review of PR 248): only a result the live confirmation watermark covers; a predicted one is not a completed match (ko_after_disconnect).
            if (const int w = ko_after_disconnect()) { g.sess.abort("match over (the opponent ended on the KO)"); std::fprintf(stderr, "[net] match over, not a disconnect\n"); end_with(jkr::disconnect_end_text(w), true); return; }
            g.sess.abort("opponent disconnected"); end_with(jkr::disconnect_end_text(0)); return;
        case SessionEventKind::Desync:   // includes a base-tick mismatch: the per-tick hash carries the tick number
            if (g.bench) {   // ENHANCEMENT (rollback bench): a re-run tick differed from its first run (non-determinism the snapshot misses): counted, logged, the bench goes on
                if (g.bs.first_desync < 0) g.bs.first_desync = e.tick;
                if (g.bs.desyncs++ < 20) std::fprintf(stderr, "[bench] RE-RUN DIFFERS at tick %d (session-relative; base %u): first run %08x, re-run %08x\n", e.tick, g.base, e.remote_hash, e.local_hash);
                break;
            }
            std::fprintf(stderr, "[net] DESYNC at tick %u (stepper tick numbering, session-relative; add the base %u): local=%08x remote=%08x (player %d)\n", (unsigned)e.tick, g.base, e.local_hash, e.remote_hash, e.handle + 1);
            if (e.tick <= 3) std::fprintf(stderr, "[net] base mismatch suspected: the desync is at the first compared ticks; the two peers probably armed at different ticks (local base %u; the base is part of the per-tick hash, it is not exchanged)\n", g.base);
            // FIX (test13, room 38: only 3 of 4 PCs logged the desync): GekkoNet queues this PC's checksum of the compared frame in the same update that found
            // the split and sends it at the next poll. The abort below leaves the session (gekko_disconnect_actor), which marks every peer disconnected BEFORE it
            // flushes, and a disconnected peer gets no broadcast (backend.cpp SendDataToAll): the checksum never left. One poll first sends it to every peer while
            // they are still connected, so each of them finds the same split and logs DESYNC with both hashes (instead of "Connection lost").
            g.sess.poll();
            g_rep.note("desync at session tick " + std::to_string(e.tick) + ": local " + jsx_hex8(e.local_hash) + ", remote " + jsx_hex8(e.remote_hash) + " (player " + std::to_string(e.handle + 1) + ")");
            // FIX (test15, ranked score rule): the other PC learns it was a desync (its end is "match cancelled", not a peer loss = a win). FIX (test15 review
            // M1): ranked links only; a Friendly / Unknown link keeps the old order (every PC logs its own DESYNC line with both hashes)
            if (g_rk.link) send_failure_cancel();
            g.sess.abort("desync detected"); end_with("Desync detected: match ended"); return;
        default: break;
        }
    }
    // FIX (frame clock stall): the lockstep clock gave up on the guest (no vblank taken for 60 s); end_with's jsp_stepper_lockstep(0) clears the flag.
    // FIX (review of PR 248): checked before the session failure, because the session's keepalive worker may have ended the session on it already (the host
    // abort request, jsp_host_abort.h: the peer saw the disconnect there); the handshake Cancel names the reason to the peer once this boundary runs.
    if (jsp_stepper_lockstep_failed()) { g.sess.abort("frame clock stalled"); if (!g.stall_told.exchange(true)) send_failure_cancel(); end_with("Match ended: the game stopped taking vblanks"); return; }
    if (g.sess.failed()) { send_failure_cancel(); end_with("Rollback session ended: " + g.sess.failure()); return; }
    // FIX (a peer that never reaches the fight): handover() switched the handshake's silence checks off, so a peer that never reaches its fight left this PC on "Connecting to
    // opponent..." for good. GekkoNet's own disconnect timer only runs once the session is synchronized; until then this deadline ends the match.
    if (!g.bench && g.started_ms && !g.sess.synced() && GetTickCount64() - g.started_ms > kSyncDeadlineMs) {
        std::fprintf(stderr, "[net] the opponent's game did not join the fight within %u s of this one (no session sync)\n", (unsigned)(kSyncDeadlineMs / 1000));
        send_failure_cancel(); g.sess.abort("no session sync"); end_with("Opponent did not reach the fight: match ended"); return;
    }
    // ENHANCEMENT (online match end): a confirmed tick had a KO winner (GameGlue::confirmed). Ended quietly (no UI yet: the post-game menu is a later step) and
    // with NO abort: the GekkoNet session lingers kLingerMs and its keepalive thread keeps answering, so the other PC confirms the same tick and ends the same way
    // instead of seeing a disconnect. Without this end the boundary would wait for ticks forever once the fight scene goes and done stops.
    // FIX (review of PR 248): no Disconnected among this boundary's events (it returned above), so GekkoNet's final frame here is confirmed by every peer's
    // real inputs: the live watermark a later disconnect may end on (a disconnect fills the gone peer's slots with neutral input INSIDE an update, and
    // that update's Disconnected event is always taken before this line). The frame is the one read with the events under the session lock
    // (take_events(&ff)): a keepalive poll that queues a disconnect after them cannot move it.
    if (!g.bench) g_ko_live.live(events_ff);
    ko_scan();   // FIX (a missed KO): the earliest confirmed tick among the recorded winners
    // ENHANCEMENT (test15, ranked on rollback): a ranked link ends on the confirmed tail (jrk::tail_step); every other link at once, as before
    if (g.match_winner > 0 && rk_tail(events_ff)) { end_with(match_over_text(g.match_winner), true); return; }
    const uint64_t now = GetTickCount64();
    if (g.bench) g.bs.last_kind = op.kind != jsx::OpKind::Run ? 0 : op.replay ? 2 : 1;   // what this iteration runs (bench_iteration files its time at the next boundary)
    if (op.kind == jsx::OpKind::Run) {
        g.skip_sim = false; g.skip_pad = op.regrant;
        if (!op.regrant) g.last_run_ms = now;
        if (g.shown.rfind("Reconnecting", 0) == 0) show("");
    } else {
        g.skip_sim = true; g.skip_pad = true;   // no tick may run: skip phases 1, 2 and the pad poll (a render-only iteration) and keep presenting
        if (g.sess.synced() && now - g.last_run_ms > 1000 && !g_rk.tail_on)   // ENHANCEMENT (test15): the ranked tail's lockstep waits are not a reconnect
            show("Reconnecting... " + std::to_string((now - g.last_run_ms) / 1000) + " s (F9 held: end match)");
    }
    if (op.kind == jsx::OpKind::Run && !op.regrant && g_ps3_audio_lock_target >= 0) {   // FIX (tick-locked audio): the audio of every tick before this one, taken
        g_ps3_audio_lock_mute = op.replay ? 1 : 0;
        // FIX (choppy fight audio, see cri_cycle): with the server lock on, the tick's blocks in N parts, a server cycle after each but the last (that
        // one is below). prev is where the last boundary (or a rollback's rewind) left the audio: blocks_at(done_now - 1) on every path.
        const long long cur = audio_blocks_at(g.done_now), prev = g.done_now > g.base ? audio_blocks_at(g.done_now - 1) : cur;
        const int parts = g_cri_on.load() && cur > prev ? cri_per_tick() : 1;   // the first tick (no blocks) keeps one cycle at its time
        g_ps3_audio_lock_tick_end = cur;   // patch 3014: the idles between the parts are not a tick's end for the output side
        for (int k = 1; k < parts; k++) {
            ps3_audio_lock_set_target(prev + (cur - prev) * k / parts);
            g_jsp_main_stage = 3;   // DIAGNOSTIC
            audio_lock_wait();
            g_jsp_main_stage = 4; cri_cycle(-(int64_t)(kTbPerTick * (uint64_t)(parts - k) / (uint64_t)parts), jfi::wait_after_cycle(k, parts, fs_mode().mid));
        }
        ps3_audio_lock_set_target(cur);
        g_jsp_main_stage = 3;   // DIAGNOSTIC
        audio_lock_wait();
    }
    if (op.kind == jsx::OpKind::Run && !op.regrant) { g_jsp_main_stage = 4; cri_cycle(); }   // FIX (sound server lock): one cycle at this tick's time, after the audio blocks
    g_jsp_main_stage = 5;
    if (op.kind == jsx::OpKind::Run && op.replay && !op.regrant) jsp_stepper_rerun_tick(op.tick, (!g.bench && tick_log()) ? 1 : 0);   // DIAGNOSTIC (re-run stalls)
    hz.rerun = op.kind == jsx::OpKind::Run && op.replay && !op.regrant;   // DIAGNOSTIC (per-hitch line): the guest stretch after this boundary is replay time
    const bool rep = g.stepper.replaying();
    if (g.was_replaying && !rep) jsp_stepper_replay(0, g.done_now);   // the replay's last tick is done: fast clock and effect gate off
    g.was_replaying = rep;
    if (g.badge_every.due(now, jpnb::kRefreshMs)) {   // the status badge: at most four times a second; drawn again if another layer user closed the layer
        g.bv.path = path_word();
        if (g.badge_on) { const std::string b = jpnb::text(g.bv); if (b != g.badge_shown || !jsp_overlay_active()) { g.badge_shown = b; redraw(); } }
    }
    if (g.ping_on && !g.bench && g.ping_every.due(now, jpnb::kPingRefreshMs)) {   // the ping counter: at most twice a second; drawn again if the layer was closed
        const float ms = g.sess.stats().worst_ping_ms; const std::string pt = jpnb::ping_text(ms); const uint32_t col = jpnb::ping_rgba(ms);
        if (pt != g.ping_shown || (!pt.empty() && (col != g.ping_rgba || !jsp_overlay_active()))) { g.ping_shown = pt; g.ping_rgba = col; redraw(); }
    }
    if (g.status_every.due(now, jpnb::kLogMs) && now - g.started_ms >= 1000) {
        log_status();
        if (g_jsp_native_fight_armed) {   // FIX (swapped controls): the ownership check of the running fight, for the logs and the test drivers
            char om[256] = {}; jsp_native_fight_owner_check(om, sizeof om);
            std::fprintf(stderr, "[net] ownership check: %s\n", om);
        }
    }
    if (!g.bench) adapt_delay(now);   // not at the session's first iteration: the line at the end covers a short one
}

// ---- hooks ------------------------------------------------------------------------------------------------------------------------------------------------
typedef void (*fn_t)(ppu_context*);
enum Ev { E_BEGIN, E_P1, E_P2, E_PAD };
struct Ent { uint32_t addr; Ev ev; const char* name; };
constexpr Ent k_ents[] = { {0x00642C3C, E_BEGIN, "BeginFrame"}, {0x0064EBEC, E_P1, "F.vt[8]"}, {0x0064EF10, E_P2, "F.vt[0xC]"}, {0x003F7E2C, E_PAD, "pad_update"} };

template <int I> struct Hook {
    static fn_t orig;
    static void run(ppu_context* c)
    {
        const Ev ev = k_ents[I].ev;
        if (ev == E_BEGIN) boundary(c);
        else if (g.phase == Phase::Running) {
            if ((ev == E_P1 || ev == E_P2) && g.skip_sim) return;
            if (ev == E_PAD && (g.skip_sim || g.skip_pad)) return;   // regrant: the pad must not be polled twice for one tick (see Stepper::boundary)
        }
        if (g.bench && ev != E_BEGIN && g.phase == Phase::Running) {   // ENHANCEMENT (rollback bench): the phase's cost, filed under live or re-run (bench_phase)
            const int64_t t0 = qpc_now(); orig(c); bench_phase((int)ev, qpc_ms(t0, qpc_now())); return;
        }
        orig(c);
    }
    static void install()
    {
        if (!jsp_hook_chain::install(k_ents[I].addr, &run, &orig)) std::fprintf(stderr, "[net] no lifted function at %08X (%s)\n", k_ents[I].addr, k_ents[I].name);
    }
};
template <int I> fn_t Hook<I>::orig;
// DIAGNOSTIC (JSP_NET_LOAD_DIAG=1): the game's task list (count at 0x0094DEC4): who adds (func_00662784, func_00662F94) and removes (func_006624DC) a task
// while a session runs. One line per call: the tick, replay flag, count before and after, lr and a guest back-chain of 6 frames.
template <uint32_t A> struct TaskDiag {
    static fn_t orig;
    static void run(ppu_context* c)
    {
        const uint32_t before = vm_read32(0x0094DEC4u);
        char ch[120]; int n = 0; ch[0] = 0;
        uint32_t sp = (uint32_t)c->gpr[1];
        for (int i = 0; i < 6 && sp && !(sp & 7) && sp < 0xF0000000u; i++) {
            const uint32_t next = (uint32_t)vm_read64(sp);
            if (!next || next <= sp) break;
            n += std::snprintf(ch + n, sizeof ch - n, " %08X", (uint32_t)vm_read64(next + 0x10));
            sp = next;
        }
        const uint32_t lr = (uint32_t)c->lr;
        orig(c);
        if (g.phase == Phase::Running)
            std::fprintf(stderr, "[task] %08X tick=%u rep=%d count %x->%x lr=%08X chain%s\n", A, g.done_now, g.stepper.replaying() ? 1 : 0, before, vm_read32(0x0094DEC4u), lr, ch);
    }
    static void install() { if (!jsp_hook_chain::install(A, &run, &orig)) std::fprintf(stderr, "[task] no function at %08X\n", A); }
};
template <uint32_t A> fn_t TaskDiag<A>::orig;
// DIAGNOSTIC (local build only: the lifted file ppu_recomp_056.cpp is edited by hand to call it at the three stores to the task count 0x0094DEC4).
extern "C" void jsp_task_note(ppu_context* c, uint32_t fn, uint32_t newcount)
{
    if (g.phase != Phase::Running) return;
    char ch[160]; int n = 0; ch[0] = 0;
    uint32_t sp = (uint32_t)c->gpr[1];
    for (int i = 0; i < 10 && sp && !(sp & 7) && sp < 0xF0000000u; i++) {
        const uint32_t next = (uint32_t)vm_read64(sp);
        if (!next || next <= sp) break;
        n += std::snprintf(ch + n, sizeof ch - n, " %08X", (uint32_t)vm_read64(next + 0x10));
        sp = next;
    }
    std::fprintf(stderr, "[task] %08X tick=%u rep=%d thread=%lu count %x->%x lr=%08X chain%s%c", fn, g.done_now, g.stepper.replaying() ? 1 : 0,
                 GetCurrentThreadId(), vm_read32(0x0094DEC4u), newcount, (uint32_t)c->lr, ch, 10);
}
void task_diag_install()
{
    char b[8] = {};
    if (!(jsp_setting_get("JSP_NET_LOAD_DIAG", b, sizeof b) && b[0] == '1')) return;
    TaskDiag<0x00662784u>::install(); TaskDiag<0x00662F94u>::install(); TaskDiag<0x006624DCu>::install();
}
template <int... Is> void install_all(std::integer_sequence<int, Is...>) { (Hook<Is>::install(), ...); }
// ENHANCEMENT (rollback bench only): times the fight's scene update @0x0014EA68 (the simulation tick, also hooked by the fight hash; chained, so both run).
struct SceneTimer {
    static fn_t orig;
    static void run(ppu_context* c) { if (g.phase != Phase::Running) { orig(c); return; } const int64_t t0 = qpc_now(); orig(c); bench_phase(4, qpc_ms(t0, qpc_now())); }
    static void install() { if (!jsp_hook_chain::install(0x0014EA68u, &run, &orig)) std::fprintf(stderr, "[bench] no function at 0014EA68: no scene timing\n"); }
};
fn_t SceneTimer::orig;

// ---- the process-wide install and the per-session connection ------------------------------------------------------------------------------------------------
// ENHANCEMENT (lobby: sessions opened and closed at runtime, jsp_net_lobby.h). jsp_net_game_install used to do both at once; now:
//   install_process_wide  once per process: the frame hooks, the F9 binding, the settings text hook, the badge switch (nothing per peer)
//   conn_open / conn_close  per session: role, socket, re-psn client and room, rendezvous, link, handshake objects, pump thread; Phase Off <-> Handshake
// The start-up role paths (LISTEN / JOIN, VIA=repsn + ROLE) and jsp_net_lobby_open both call conn_open: one implementation.
struct Conn { bool host = true, repsn = false, relay = false; uint16_t port = 0; Endpoint join{}; uint64_t room = 0;
              uint64_t pair = 0;     // ENHANCEMENT (native-room pairing): the game's own room id (re-psn only; 0 = not paired)
              int players = 2, claim = -1; std::vector<std::string> expect; };   // ENHANCEMENT (4-player online): 3-4 = the re-psn mesh, this PC's battle slot, rollback names
uint32_t g_net_build = 0;     // build_id() with the mod set folded in (jsp_net_game_install)
bool g_installed = false;     // install_process_wide ran: a rollback-capable process (not the bench), so jsp_net_lobby_open may run
std::string g_lobby_why;      // jsp_net_lobby_reason (main thread)

void pick_pad_install();   // ENHANCEMENT (post-game / pick), below
void install_process_wide()
{
    if (g_installed) return;
    g_installed = true;
    // F9 is the cancel key: a VK 0x78 binding (settings pages save PAD_KEY_* as 0x78 / decimal) is dropped from the environment the pad layer reads.
    for (char** e = environ; e && *e; ++e) {
        if (std::strncmp(*e, "PAD_KEY_", 8) != 0) continue;
        const char* eq = std::strchr(*e, '='); if (!eq) continue;
        char* end = nullptr; const long vk = std::strtol(eq + 1, &end, 0);
        if (end != eq + 1 && vk == 0x78) { const std::string name(*e, (size_t)(eq - *e)); _putenv_s(name.c_str(), ""); std::fprintf(stderr, "[net] binding %s = F9 dropped (F9 is the rollback cancel key)\n", name.c_str()); e = environ - 1; }
    }
    { char bb[16] = {}; g.badge_on = jsp_setting_get(jpnb::kKey, bb, sizeof bb) && jpnb::key_on(bb); }
    { char pb[16] = {}; g.ping_on = !jsp_setting_get(jpnb::kPingKey, pb, sizeof pb) || jpnb::ping_key_on(pb); }   // default on
    jsp_session_text_hook = session_text;
    jsp_native_fight_install();   // ENHANCEMENT (native fight takeover): the hooks, all pass-through until start_session arms them in an online fight
    pick_pad_install();           // ENHANCEMENT (post-game / pick): only with JSP_ROLLBACK_PICK=1
    install_all(std::make_integer_sequence<int, sizeof k_ents / sizeof k_ents[0]>());   // inert while the phase is Off (boundary returns, the phase hooks run the original)
    task_diag_install();
}

// ENHANCEMENT (version mismatch message): this game's release name as the main menu's version line reads it (JSP_PORT_VERSION, then release.txt beside the
// exe or in its parent folder; jsp_port_menu.cpp load_version_line); "" for a local build (the message then names the build word).
std::string own_release()
{
    if (const char* v = std::getenv("JSP_PORT_VERSION")) if (jpv::valid_version(v)) return v;
    char exe[1024] = "";
    const unsigned long n = GetModuleFileNameA(nullptr, exe, sizeof exe);
    std::string dir(exe, n < sizeof exe ? n : 0);
    for (int i = 0; i < 2; i++) {
        const size_t sl = dir.find_last_of("\\/");
        if (sl == std::string::npos) break;
        dir.resize(sl);
        std::string t;
        if (FILE* f = std::fopen((dir + "\\release.txt").c_str(), "rb")) { char b[256]; t.assign(b, std::fread(b, 1, sizeof b, f)); std::fclose(f); }
        const std::string v = jpv::parse_version_txt(t);
        if (!v.empty()) return v;
    }
    return "";
}
// Opens the connection of one session and enters Phase::Handshake, as the start-up path always did. false + why / code: nothing is left open (the caller logs
// why and calls conn_close to be sure). Main thread, with the pump thread stopped.
bool conn_open(const Conn& c, std::string* why, jpno::Refusal* code)
{
    g_close_peer_left = false;   // a new link: no close reason yet (log text only)
    RepsnIdentity rid;
    g.host = c.host; g.listen_port = c.port; g.join = c.join;
    g_ad_carry = jpdr::Carry();   // ENHANCEMENT (rematch carry): a new link starts from the manifest
    if (c.repsn) {   // ENHANCEMENT (rollback over re-psn): a room on the player's re-psn server arranges the session; our UdpMux socket is the P2P socket
        char srv[160] = {}, nm[64] = {}, cid[24] = {}; int rep_rtt = 0;
        if (!jsp_online_repsn_identity(srv, sizeof srv, nm, sizeof nm, cid, sizeof cid, &rep_rtt) || !parse_server(srv, rid.host, rid.port) || !nm[0]) {
            *code = jpno::Refusal::RepsnNoIdentity; *why = "re-psn: no server / online name in repsn.ini (set them on the Online page under Delay)"; return false;
        }
        if (std::strlen(nm) > 16) { *code = jpno::Refusal::RepsnLongName; *why = std::string("re-psn: the online name '") + nm + "' is longer than 16 characters (repsn.ini name=)"; return false; }
        std::snprintf(g.presence_srv, sizeof g.presence_srv, "%s", srv);
        rid.name = nm; if (cid[0]) rid.comm_id = cid; rid.report_rtt = rep_rtt != 0;
        if (c.pair) {   // ENHANCEMENT (native-room pairing): our client runs NEXT to the game's own one on the same server: a name and a communication id of its own (jsp_net_repsn.h)
            rid.name = rollback_name(rid.name);
            char nc[24] = {};
            if (!jsp_setting_get("JSP_ROLLBACK_NATIVE_COMM", nc, sizeof nc) || !nc[0]) rid.comm_id = rollback_comm_id(rid.comm_id);
            else if (std::strcmp(nc, "same") != 0) rid.comm_id = nc;
        }
    }
    std::string err;
    // the host binds its port; over re-psn a fixed port is optional (0 = any, firewalls); a direct join takes any port
    if (!g.mux.open(c.host || c.repsn ? c.port : 0, &err)) { *code = jpno::Refusal::NoSocket; *why = "cannot open the UDP socket: " + err; g.presence_srv[0] = 0; return false; }
    g.caps.build = g_net_build;   // build_id() with the mod set folded in
    // local preferences into the effective-value object (the proposal of a host starts from these; a client's own layer sits under the host's). Read per
    // session, so a setting changed in the game before a lobby opens counts.
    for (size_t i = 0; i < jpsm::kCount; ++i) {
        const jpsm::Id id = static_cast<jpsm::Id>(i);
        char t[64]; uint32_t v;
        if (jsp_setting_get(jpsm::rule(id).name, t, sizeof t) && t[0] && text_to_canon(id, t, &v) && jpsm::in_range(id, v)) g.ev.set_local(id, v);
    }
    g.ev.set_local(jpsm::Id::Rollback, 1);
    g.hub.reset(new MessageHub(g.mux));
    if (c.repsn) {
        g.rp.reset(new PsnrClientTransport(g.mux, rid));
        RePsnRendezvous::Config rc; rc.host = c.host; rc.build = g.caps.build; rc.allow_relay = c.relay; rc.local_count = 1;
        rc.release = own_release();   // ENHANCEMENT (version mismatch message)
        rc.pair = c.pair;   // ENHANCEMENT (native-room pairing): only the rollback room of the same native room (0: the plain record, as before)
        // TEST ONLY (JSP_ROLLBACK_FORCE_RELAY=1, gated by JSP_ROLLBACK_ALLOW_DEBUG=1 like the other test knobs): skip the direct try, use the relay at once
        if (env_on("JSP_ROLLBACK_ALLOW_DEBUG") && env_on("JSP_ROLLBACK_FORCE_RELAY")) {
            rc.force_relay = true;
            std::fprintf(stderr, "[net] TEST: re-psn relay forced (JSP_ROLLBACK_FORCE_RELAY=1; used only when relay is allowed (%s) and the server offers it)\n", c.relay ? "yes" : "no");
        }
        if (!c.host && c.room) { rc.join_room = c.room; std::fprintf(stderr, "[net] re-psn: joining room %llu\n", (unsigned long long)rc.join_room); }   // ENHANCEMENT (Discord Join): that room, not the oldest
        if (c.players > 2) { rc.players = (uint8_t)c.players; rc.expect_names = c.expect; }   // ENHANCEMENT (4-player online): the mesh (jsp_net_repsn.h)
        g.rrz = new RePsnRendezvous(*g.rp, g.mux, *g.hub, rc);
        if (c.players > 2) {   // the N-peer HELO/PLN2 over the mesh's links: the claim is this PC's room record index, peers' endpoints from this PC's own re-psn view
            const int claim = c.claim;
            g.rrz->make_mesh_inner = [claim](const RePsnRendezvous::MeshStart& s) -> IRendezvous* {   // pump thread, inside rz->poll()
                std::fprintf(stderr, "[net] re-psn mesh: %zu members, every link up; %s, claiming slot %d\n", s.members.size(), s.host ? "hosting the plan" : "asking the owner for the plan", claim);
                return jsp4::make_mesh_inner(g.mux, *g.hub, s, claim);
            };
            g.rrz->on_link = [](const RePsnRendezvous::LinkInfo& l) { std::fprintf(stderr, "[net] re-psn link to %s: %s\n", l.name.c_str(), path_name(l.path)); };
        }
        g.rrz->on_progress = [](const std::string& line, const std::string& n1, const std::string& n2) {   // runs inside rz->poll() (the pump thread): every 10 s while waiting
            std::fprintf(stderr, "[net] %s\n", line.c_str());
            if (g.rrz && g.rrz->room_id()) g.presence_room = g.rrz->room_id();   // same thread as the rendezvous
            g_rdv.waiting(n1, n2);
        };
        g.rrz->on_path = [](Path p, uint32_t peer_user) {   // runs inside rz->poll() (the pump thread)
            g.rp->set_peer_user(peer_user);
            g.rp->set_relay_mode(p == Path::Relay);   // Relay: every datagram to the peer goes through the server from now on, until the session ends
            std::fprintf(stderr, "[net] re-psn path: %s\n", path_name(p));
        };
        g.rz.reset(g.rrz);
        g.rp->start(c.relay);
    } else g.rz.reset(g.host ? new DirectRendezvous(g.mux, *g.hub, 1, random_session_id()) : new DirectRendezvous(g.mux, *g.hub, 1, g.join));
    g.link.reset(new M2LinkT<jpsm::Transport>(g.mux));
    g.flow.close(); g.menu_nto = 0; g.pick_link = c.pair && pick_on();   // ENHANCEMENT (post-game / pick): native-room links only (the prompt drives the game's own room)
    // ENHANCEMENT (test14, online 1 vs 1): 2-player Friendly Match native-room links only (not a room seen as Ranked: lane J's rules, or its last scene
    // evidence when detection is log-only). The offer is fixed for the link; a room where the host's start waited too long plays 2 vs 2 (review 3).
    g_one_link = c.pair != 0 && c.players == 2 && !g_rk.link && !(g_rk_ranked_ms.load() && g_rk_ranked_ms.load() > g_rk_friendly_ms.load());
    g_one_link_offer = g_one_link && c.pair != g_one_giveup_room ? one_offer() : jsp1::TWO;
    g_one_role = g_one_link ? (c.host ? 1 : 2) : g_one_role.load();
    g_one_offer_now = g_one_link && c.host ? (g_one_link_offer == jsp1::ONE ? 1 : 2) : -1;
    g_one_plan_block = g_one_link && c.host && g_one_link_offer == jsp1::ONE ? 1 : 0;   // FIX (review 1c): until the plan opens the agreement
    if (c.pair && c.players == 2 && !g_one_link)   // FIX (test14 field): never silent (the other PC would wait for an answer that never comes)
        std::fprintf(stderr, "[net] 1v1: not on this link (%s): this PC plays 2 vs 2 and answers no 1 vs 1 offer\n",
                     g_rk.link ? "the room is a Ranked Match room" : "the last room scene seen was the Ranked Match one");
    else if (g_one_link && c.host && g_one_link_offer != jsp1::ONE && c.pair == g_one_giveup_room)
        std::fprintf(stderr, "[net] 1v1: this room gave 1 vs 1 up earlier: offering 2 vs 2\n");
    g.phase = Phase::Handshake;
    if (c.repsn) std::fprintf(stderr, "[net] re-psn: %s a room on %s:%u as %s (relay %s), local UDP port %u%s\n", g.host ? "creating" : "joining", rid.host.c_str(), (unsigned)rid.port, rid.name.c_str(), c.relay ? "allowed" : "not allowed", (unsigned)g.mux.local_port(),
                              c.pair ? (" (paired with the game's room " + std::to_string((unsigned long long)c.pair) + ", comm id " + rid.comm_id + ")").c_str() : "");
    else std::fprintf(stderr, "[net] listening/joining: %s, local UDP port %u\n", g.host ? "host" : to_string(g.join).c_str(), (unsigned)g.mux.local_port());
    g.pump.start(g.mux, *g.link,
        [](uint8_t peer, const uint8_t* d, size_t n, uint64_t ms) {   // runs on the pump thread under its mutex
            if (n && d[0] == jsp1::kTag) {   // ENHANCEMENT (test14, online 1 vs 1): the mode messages, of this link's other PC only
                if (g_one.is_open() && !g.plan.remotes.empty() && peer == g.plan.remotes[0].peer) {
                    if (n == 1 + jsp1::kMsgLen) {
                        const bool had = g_one.host() ? g_one.acked_rev() != 0 : g_one.held_rev() != 0;
                        if (g_one.receive_bytes(d + 1, n - 1, ms) && !had)
                            std::fprintf(stderr, "[net] 1v1: first %s from the other PC (%s)\n", g_one.host() ? "answer" : "offer",
                                         g_one.host() ? (g_one.peer_off() ? "its JSP_ONLINE_1V1 is off: 2 vs 2" : jsp1::mode_text(g_one.applied(ms))) : jsp1::mode_text(g_one.held_mode()));
                    } else if (n == 1 + jsp1::kReportLen) g_one.receive_report_bytes(d + 1, n - 1);
                    one_mirror(ms);
                }
                return;
            }
            if (n && d[0] == jspnet::kLinkTagRanked) {   // FIX (test15 review M5): another PC's ranked end report
                uint64_t sid = 0; uint32_t mk = 0; jrk::Report r = jrk::Report::None;
                // FIX (test15 review round 2): only this link's (session id) CURRENT match (a straggler or a forged report of another match is dropped)
                if (g.plan_ready && jrk::decode_report(jspnet::kLinkTagRanked, d, n, &sid, &mk, &r) && sid == g.plan.session_id && mk == g.match_k) {
                    const uint8_t c0 = g_rk_reps.clean_of(mk), f0 = g_rk_reps.failed_of(mk), q0 = g_rk_reps.quit_of(mk);
                    g_rk_reps.got(mk, peer, r);
                    if (g_rk_reps.clean_of(mk) != c0 || g_rk_reps.failed_of(mk) != f0 || g_rk_reps.quit_of(mk) != q0)
                        std::fprintf(stderr, "[net] ranked: PC %u reports its end of match %u: %s\n", (unsigned)peer, (unsigned)mk,
                                     r == jrk::Report::Failed ? "FAILED (a desync or a session failure there)" : r == jrk::Report::Quit ? "QUIT (that player quit before the KO)" : "clean");
                }
                return;
            }
            if (n && d[0] == jseat::kTag) {   // FIX (test17, Ranked 2 vs 2): another PC's seat (jsp_net_seat.h), of this link's current match only
                uint64_t sid = 0; uint32_t mk = 0; jseat::Seat s;
                if (g.plan_ready && g_rk.link && jseat::decode(d, n, &sid, &mk, &s) && sid == g.plan.session_id && mk == g.match_k) {
                    if (g_seat.match != mk) seat_reset(mk);
                    g_seat.on = jseat::applies(g_rk.link, (int)g.plan.total_players);
                    if (g_seat.on && !g_seat.decided) {   // the sender's slot as this PC's plan has it (the plan is remapped only once decided)
                        int from = -1; for (const PeerSlots& r : g.plan.remotes) if (r.peer == peer && r.count == 1) from = r.first_slot;
                        if (g_seat.got.got(from, s))
                            std::fprintf(stderr, "[net] ranked seats: PC %u (rollback slot %d) is member %u in place %u of its builder records\n", (unsigned)peer, from, (unsigned)s.member, (unsigned)s.record + 1);
                        else if (g_seat.got.clash) std::fprintf(stderr, "[net] ranked seats: a seat of PC %u does not fit the plan: %s\n", (unsigned)peer, g_seat.got.clash_text.c_str());
                    }
                }
                return;
            }
            if (g.flow.route(peer, d, n, ms)) {   // ENHANCEMENT (post-game / pick): a 'P' / 'C' message of that peer (before match_peek: it belongs to the match that ended)
                if (!g.flow.is_open() && g.flow.off_hellos() == 1)   // FIX (pick7): the other PC asks for the menu, this one runs none (once per link)
                    std::fprintf(stderr, "[net] postgame: the other PC has JSP_ROLLBACK_PICK=1, %s: the after-match menu stays off on both PCs for this link\n",
                                 pick_on() ? (pick_multi_on() ? "but this link runs no menu here (its plan does not fit the menu)" : "but this link runs no menu here (not a 2-player native-room link)")
                                           : "this PC has not");
                return;
            }
            if (g.plan_ready) {   // ENHANCEMENT (same-link rematch): which match of this link the datagram belongs to (jsp_net_match.h)
                uint32_t to = 0;
                const MatchMsg mm = match_peek(g.plan.session_id, g.match_k, d, n, &to);
                if (mm == MatchMsg::Beacon || mm == MatchMsg::Older) return;   // a beacon is not for the objects; an earlier match's straggler is dropped
                if (mm == MatchMsg::Newer) {   // the other side is at a later match: the main thread re-arms there (match_poll); its next repeat reaches the new objects
                    uint32_t cur = g.match_jump.load();
                    while (to > cur && !g.match_jump.compare_exchange_weak(cur, to)) {}
                    return;
                }
            }
            if (g.host && g.mh) g.mh->on_message(peer, d, n, ms);
            else if (!g.host && g.mc) g.mc->on_message(peer, d, n, ms);
        },
        [](uint64_t t) { pump_tick(t); }, 100);
    return true;
}

// Tears down what conn_open built and returns to Phase::Off with the per-connection state reset. Tell the peer BEFORE (a Cancel / leave, or the session's
// abort): this only closes. Main thread. A match must already be ended (end_with): the stepper hook, the locks and the settings layer are its business.
void conn_close()
{
    g.pump.stop();                    // joins the pump thread: nothing touches the handshake objects, the rendezvous or the re-psn client after this
    g.ev.clear();                     // a settings layer still installed (closed mid-handshake) is removed; restored() tells the settings reader
    g.mh.reset(); g.mc.reset();
    { std::lock_guard<std::mutex> lk(g.pump.mutex()); g.link.reset(); g.flow.close(); g.menu_nto = 0;   // FIX (test13 review 4): jsp_net_quitting (main thread) reads them under it
      // ENHANCEMENT (test14, online 1 vs 1): the agreement goes with the link; a host that offered 1 vs 1 keeps its start blocked for the cooldown
      if (g_one.is_open()) {
          const uint64_t t = now_ms();
          g_one.close(t); one_mirror(t);   // both keep the agreed mode kHoldMs (jsp1::ModeLink::close)
          if (g_one.cool_until() > t) std::fprintf(stderr, "[net] 1v1: link closed: the host's start waits %llu s (the other PC may still hold 1 vs 1)\n", (unsigned long long)(jsp1::kCooldownMs / 1000));
      }
      g_one_block = 0; g_one_plan_block = 0; g_one_offer_now = -1; g_one_link = false;
      g_rk_reps = jrk::Reports(); g_rk_tx_left = 0;   // FIX (test15 review M5): the end reports belong to the link (a running watch ends at its time)
      seat_reset(0); }                                  // FIX (test17): and so do the seats
    g.rz.reset(); g.rrz = nullptr;    // the rendezvous uses the re-psn client and the hub: first
    g.rp.reset();                     // leaves the room, closes the server connection, takes its hooks off the mux
    g.hub.reset();
    g.sess.stop(); g.ended_ms = 0;    // GekkoNet's adapter is bound to this mux: before the socket goes
    g.mux.close(); g.mux.set_link_model(LinkModel());   // a TEST link impairment (JSP_NET_LINK) does not carry over to the next session
    g_rdv.ended();
    g.presence_room = 0; g.presence_srv[0] = 0; g.path_kind = 0; g.path_line.clear(); g.path_until = 0;
    g.plan = SessionPlan(); g.plan_ready = g.proposed = false; g.propose_tries = 0;
    g.m2_started = false; g.m2_ended = false; g.evidence_ready = false;
    { std::lock_guard<std::mutex> lk(g.txt_mu); g.fail_text.clear(); g.m2_text.clear(); }
    g.m2_display.clear(); g.m2_quiet = false;
    g.ev_first = g.ev_next = g.wait_next = 0; g.hs_last = -2;
    g.listen_port = 0; g.join = Endpoint{};
    g.match_k = 0; g.match_jump = 0; g.beacon_next = 0; g.fresh_gate = false;   // ENHANCEMENT (same-link rematch): the counter belongs to the link
    g_ad_carry = jpdr::Carry();   // ENHANCEMENT (rematch carry): so does the carried input delay
    g.flow.close(); g.menu_nto = 0; g.pick_link = false; g_pick_active = 0;   // ENHANCEMENT (post-game / pick): a new link never reuses a pair (the pump thread is stopped)
    rk_hold(false); g_rk.link = false; g_rk.lp = jrk::Policy(); g_rk.rearm_said = false; g_rk.arm_pending = false; g_rk.link_open = false; g_rk_decides.store(false); g_rk_agree.store(false);   // ENHANCEMENT (test14): the ranked rules belong to the link
    g.phase = Phase::Off;
    show(""); badge(""); ping_hide();
}

// ---- ENHANCEMENT (native-room pairing): the rollback link follows the game's own Online Battle room ----------------------------------------------------------------
// Players meet in the game's own Online Battle menus (a Friendly Match room over re-psn, the runtime's Matching2 emulation; patch 7924 lets us read the room).
// While this game is in a native room with exactly one other member, a rollback link to that player is opened through re-psn and PAIRED BY THE NATIVE ROOM: the
// native room owner hosts (battle slot 0, GekkoNet slot 0), and the rollback room's record carries the native room id (jsp_net_repsn.h make_record), so a
// joiner takes only the rollback room of its own native room. It opens while the players are still in the room (the fight starts tens of seconds later), so the
// fight start costs nothing; the first match arms as soon as the settings handshake is done and starts at the fight's anchor, as every rollback match does.
// It closes when the native room is left (not in a room, another room, or fewer than 2 members, for 1 s). After every match the same link arms the next one
// (match_arm, after the fight is gone: boundary's fresh_gate). The link uses its own UDP port (any free one; the game's P2P socket keeps its own) and the player's
// relay choice (JSP_ROLLBACK_RELAY). JSP_ROLLBACK_NATIVE: on by default in the lobby start (JSP_ROLLBACK=1 with no role key); 0 turns it off. The start-up role
// paths and the bench never use it. A link opened by jsp_net_lobby_open is left alone.
extern "C" int ps3_np_matching2_room(uint64_t* room, int* members, int* max, int* is_owner, char* peer, int peer_n);   // toolkit patch 7924; any thread
struct Native {
    bool on = false;              // jsp_net_game_install: lobby start and JSP_ROLLBACK_NATIVE not 0
    bool link = false;            // the open link is ours (opened by native_open)
    uint64_t room = 0;            // the native room the link is paired with
    uint64_t seen_room = 0, seen_since = 0, away_since = 0, next_poll = 0, retry_at = 0, rearm_at = 0;
    int tries = 0, fails = 0;     // link opens for this native room; matches in a row that did not end normally on this link
    uint64_t given_up = 0;        // a native room this game stopped trying with (until it is in another one)
    int players = 0;              // ENHANCEMENT (4-player online): the rollback players the open link was planned for (2..4)
    int seen_players = 0;         // the count seen_since belongs to (a change restarts the settle wait)
    uint64_t claim_said = 0;      // last "waiting for the room records" line
    uint64_t replan_since = 0;    // FIX (review): the count differs from the planned one since then (a re-plan waits kReplanDebounceMs)
    bool replan_next = false;     // FIX (review): the last session refused on a slot mismatch: plan again from the records that fight filled
    bool replan_count = false;    // FIX (review, optional item): that refusal was the player-count check (only a changed room count needs a new plan)
} g_nat;
constexpr uint64_t kReplanDebounceMs = 1500;   // FIX (a 4-copy run: a 3-player rendezvous failed visibly while the 4th joined): the count must hold this long before a re-plan
// ENHANCEMENT (test13, the 3-4 player leave rule, jsp_net_menu4.h): set by pick_frame when another player left the menu's link; read by native_poll. Main thread.
jspm4::LeaveWait g_nat_leave;
void g_nat_replan_next(bool count) { if (!g_nat.replan_next) g_nat.replan_count = count; else if (!count) g_nat.replan_count = false; g_nat.replan_next = true; }
// ENHANCEMENT (4-player online): TEST ONLY knob kept at 0 in play (JSP_NET_TEST_BOTS needs JSP_ROLLBACK_ALLOW_DEBUG=1): extra rollback peers that are not in
// the native room. No bot ships with this change (four real copies are the test), so it stays 0 unless set by hand.
int test_bots()
{
    static int b = -1;
    if (b < 0) { const char* e = std::getenv("JSP_NET_TEST_BOTS"); b = env_on("JSP_ROLLBACK_ALLOW_DEBUG") && e ? std::atoi(e) : 0; if (b < 0 || b > 2) b = 0; }
    return b;
}
// A room of 3-4 is opened once it is full (the setting's count, or the room's own maximum) for 0.5 s, or once its member count held this long: players join
// one by one, and a link planned for 2 or 3 would be re-planned (close and reopen) on every join before the fight.
constexpr uint64_t kRoomSettleMs = 4000;

void native_close(const char* why)
{
    log("native room", std::string(why) + ": closing the rollback link");
    g_nat.link = false; g_nat.room = 0; g_nat.away_since = 0; g_nat.rearm_at = 0;
    jsp_net_lobby_close();   // tells the other player (the session's disconnect, or a handshake Cancel / leave) and closes everything
}
// ENHANCEMENT (test14, online 1 vs 1; FIX review 3): the host's wait on screen and its limit. While the start is blocked and the gate held a Cross in
// this wait: the message line says so (the cooldown has its own line); after kGiveUpMs of that the link is closed and the room plays 2 vs 2 (its
// next links offer 2 vs 2; the cooldown of the closed link still runs). Main thread (native_poll).
const char* const kOneWaitText = "1 vs 1: waiting for the other player to confirm...";
const char* const kOneCoolText = "1 vs 1: the link was closed, the fight can start in a few seconds";
const char* const kOneGaveText = "1 vs 1 was not confirmed: this room plays 2 vs 2";
void one_poll(uint64_t now)
{
    static uint64_t gave_until = 0;
    static jsp1::WaitWatch ww;   // FIX (review M1): the give-up from a real start attempt; a one-tick drop of the wait keeps its clock
    if (gave_until) { if (now < gave_until) return; gave_until = 0; if (g.shown == kOneGaveText) show(""); }
    const bool wait = g_one_block.load() || g_one_plan_block.load() || g_one_pre_block.load();   // FIX (test14 field): the pre-plan block too
    const bool cool = now_ms() < g_one_cool.load();   // FIX (review 2, 6): the cooldown's own clock (jspnet's); `now` is GetTickCount64, as the gate's held time
    const unsigned long long held = jsp_native_1v1_held_ms();
    bool recent = false;
    if (ww.step(wait, held, jsp_native_1v1_held_presses(), now, &recent)) {
        if (g_nat.link) {
            g_one_giveup_room = g_nat.room;
            std::fprintf(stderr, "[net] 1v1: the start waited %llu s for the other PC: this room plays 2 vs 2 now\n", (unsigned long long)(jsp1::kGiveUpMs / 1000));
            native_close("1 vs 1: no answer from the other PC");
        } else if (g_one_pre_block.load()) {   // FIX (test14 field): no link was ever planned: the room plays 2 vs 2, the start is free
            g_one_giveup_room = g_one_pre_room; g_one_pre_block = 0;
            std::fprintf(stderr, "[net] 1v1: the start waited %llu s and no rollback link was planned: this room plays 2 vs 2 now\n", (unsigned long long)(jsp1::kGiveUpMs / 1000));
        } else return;
        show(kOneGaveText); gave_until = now + 8000;
        return;
    }
    const bool waiting = wait || ww.on;   // a one-tick gap keeps the wait's notice
    const bool pressed = waiting ? recent : cool && held && held <= now && now - held < 10000;
    if (pressed) show(waiting ? kOneWaitText : kOneCoolText);
    else if (g.shown == kOneWaitText || g.shown == kOneCoolText) show("");
}
void native_open(uint64_t room, bool owner, int players, int claim, const std::vector<std::string>& expect)
{
    Conn c; c.repsn = true; c.host = owner; c.pair = room;
    c.players = players; c.claim = claim; c.expect = expect;   // ENHANCEMENT (4-player online): 2 = the 2-player path, unchanged
    { char r[8] = {}; c.relay = jsp_setting_get(jpno::kKeyRelay, r, sizeof r) && jpno::flag_on(r); }   // the player's relay choice
    if (const char* w = jmods::rollback_gate(jsp_mods_copy_mismatch() != 0)) { log("native room: no rollback link", std::string("rollback refused: ") + w); g_nat.given_up = room; return; }
    reset_match();   // the fight hash forgets any earlier fight (no fight runs: native_poll waits for the HUD to be gone)
    std::string why; jpno::Refusal code = jpno::Refusal::None;
    if (!conn_open(c, &why, &code)) { conn_close(); log("native room: no rollback link", why); g_nat.given_up = room; return; }
    g_nat.link = true; g_nat.room = room; g_nat.tries++; g_nat.fails = 0; g_nat.rearm_at = 0; g_nat.away_since = 0; g_nat.players = players;
    g_nat.replan_next = false; g_nat.replan_count = false;   // a new plan: an earlier refusal's re-plan is done
    std::fprintf(stderr, "[net] native room %llu: %d players, rollback link opening as %s (try %d), build %08x%s\n", (unsigned long long)room, players, owner ? "host (room owner)" : "client", g_nat.tries, g.caps.build,
                 players > 2 ? (", slot claim " + std::to_string(claim)).c_str() : "");
}
// ENHANCEMENT (version mismatch message): the message line kept after the link closed (conn_close clears it), until the fight is drawn or kVersionMsgMs passed.
constexpr uint64_t kVersionMsgMs = 30000;
std::string g_vmsg; uint64_t g_vmsg_until = 0;
// The open link of a native room, between matches: a failed rendezvous is tried again a little later (3 times per native room); an ended match arms the next one.
void native_maintain(uint64_t now)
{
    if (g.phase.load() != Phase::Ended) { g_nat.rearm_at = 0; return; }
    bool ready, vm = false; std::string v1, v2;   // ENHANCEMENT (version mismatch message): the failure's notice, which conn_close clears
    { std::lock_guard<std::mutex> lk(g.pump.mutex()); ready = g.plan_ready; if (g.rrz) { vm = g.rrz->version_mismatch(); v1 = g.rrz->notice1(); v2 = g.rrz->notice2(); } }
    if (!ready) {   // the two games did not meet over the rollback room (the reason is in the log and on the menu notice)
        const uint64_t room = g_nat.room;
        g_nat.link = false; g_nat.room = 0;
        conn_close();
        g_nat.seen_room = room; g_nat.seen_since = now;
        // FIX (a 4-copy run): a rendezvous that failed because the room's count changed meanwhile (a 4th joined while 3 met; one of them already re-planned and left)
        // is superseded, not a failure: no notice (conn_close cleared it; vm is false then), no try counted; the room's new count is planned after the settle
        uint64_t r = 0; int mem = 0, mx = 0, own = 0;
        if (ps3_np_matching2_room(&r, &mem, &mx, &own, nullptr, 0) == 2 && r == room && jsp4::link_players(mem, test_bots(), max_players()) != g_nat.players) {
            log("native room", "the rendezvous ended while the room's player count changed: planned again, not counted as a try");
            g_nat.tries = g_nat.tries > 0 ? g_nat.tries - 1 : 0; g_nat.seen_players = 0; return;
        }
        if (!v1.empty()) g_rdv.failed(v1, v2);   // the menu notice comes back (a retry's waiting text replaces it)
        if (vm) {   // another version: no retry can help; the message line comes back too
            g_nat.given_up = room; log("native room", "the other player runs another version: no rollback in this room");
            show(v1); g_vmsg = v1; g_vmsg_until = now + kVersionMsgMs;
        }
        else if (g_nat.tries >= 3) { g_nat.given_up = room; log("native room", "the rollback link could not be made 3 times: no rollback in this room"); }
        else g_nat.retry_at = now + 5000;
        return;
    }
    // FIX (test10 friends: 5 cancelled matches in one fight): a session refused because the fight's players do not fit the plan is not re-armed into the
    // same fight (each re-arm met the same fight and was refused again); native_poll plans the link again once the fight is over. Not counted as a failure.
    if (g_nat.replan_next) { g_nat.rearm_at = 0; return; }
    // ENHANCEMENT (test14, Ranked Match): one fight per ranked room, then the game's own ranked flow (results, the next search): no match is armed again on
    // this link (an unexpected second fight in the same room plays on the game's own netcode); the link closes when the room is left.
    if (g_rk.link && !g_rk.lp.rearm) {
        if (!g_rk.rearm_said) { g_rk.rearm_said = true; log("ranked", "the ranked match on this link is over: no further match is armed in this room"); }
        g_nat.rearm_at = 0; return;
    }
    // ENHANCEMENT (post-game / pick): the next match is not armed while the prompt is open or the pick round runs (pick_frame acts on the outcome)
    { std::lock_guard<std::mutex> lk(g.pump.mutex()); if (g.flow.hold()) { g_nat.rearm_at = 0; return; } }
    if (!g_nat.rearm_at) { if (g.last_end_ok) g_nat.fails = 0; else g_nat.fails++; g_nat.rearm_at = now + (g.last_end_ok ? 300 : 2000); return; }
    if (now < g_nat.rearm_at) return;
    g_nat.rearm_at = 0;
    if (g_nat.fails >= 5) { const uint64_t room = g_nat.room; native_close("5 matches in a row ended badly on this link"); g_nat.given_up = room; return; }
    match_arm(std::max(g.match_k + 1, g.match_jump.load()));
}
void native_poll()
{
    if (!g_nat.on) return;
    const uint64_t now = GetTickCount64();
    if (now < g_nat.next_poll) return;
    g_nat.next_poll = now + 100;
    one_poll(now);   // ENHANCEMENT (test14, online 1 vs 1): the host's wait notice and its give-up
    if (g_vmsg_until && (now >= g_vmsg_until || g_hud_idle == 0)) { g_vmsg_until = 0; if (g.shown == g_vmsg) show(""); }   // the version mismatch line: until the fight or its time
    uint64_t room = 0; int members = 0, max = 0, own = 0; char peer[64] = {};
    const int st = ps3_np_matching2_room(&room, &members, &max, &own, peer, (int)sizeof peer);
    if (st == 2 && room && room != g_rk.cur_room) { g_rk.prev_room = g_rk.cur_room; g_rk.cur_room = room; }   // FIX (test17, diagnostics): a ranked pair room comes before its battle room
    const int mp = max_players(), want = st == 2 ? jsp4::link_players(members, test_bots(), mp) : 0;   // ENHANCEMENT (4-player online): 2..4, 0 = no link
    // ENHANCEMENT (test14, Ranked Match, jsp_net_ranked.h): the room's kind (from the scene that drives the matching) and what a link may do in it
    // FIX (review 1, 2): logged per room in every mode; acted on only with JSP_ROLLBACK_RANKED_DETECT=1, and only when a link OPENS (an open link keeps its rules)
    const jrk::Kind rkind = jrk::effective(rk_see(st == 2 ? room : 0), g_rk.detect);
    const jrk::Policy rpol = jrk::policy(rkind, g_rk.on, g_rk.gate);
    g_rk.link_open = g_nat.link;
    {   // FIX (test15 review round 2, R2-L4): the game called RecordScore and patch 7960 refused it: one ranked line with the room it was asked in
        // (the count only moves while a ranked hold is on: never with JSP_ROLLBACK_RANKED off)
        const unsigned h = ps3_np_score_held();
        if (h != g_rk.held_seen) {
            std::fprintf(stderr, "[net] ranked: the game asked for %u score upload(s) (RecordScore) and patch 7960 REFUSED them [room %llu, %s; ranked link room %llu]\n",
                         h - g_rk.held_seen, (unsigned long long)(st == 2 ? room : 0), jrk::kind_text(st == 2 ? g_rk.rk.kind : jrk::Kind::Unknown), (unsigned long long)g_rk.link_room);
            g_rk.held_seen = h;
        }
    }
    if (g_rk.watch_until) {   // FIX (test15 review M5): an allowed ranked end waits for the other PCs' end reports
        uint8_t cl = 0, fl = 0;
        // FIX (test15 review round 2, R2-H1): a Quit report is a clean end there (that PC found no failure)
        { std::lock_guard<std::mutex> lk(g.pump.mutex()); cl = g_rk_reps.clean_of(g_rk.watch_match) | g_rk_reps.quit_of(g_rk.watch_match); fl = g_rk_reps.failed_of(g_rk.watch_match); }
        const jrk::Watch w = jrk::watch_step(g_rk.watch_expect, cl, fl, now, g_rk.watch_until);
        if (w != jrk::Watch::Wait) {
            g_rk.watch_until = 0;
            if (w == jrk::Watch::Refuse) {
                g_rk.after.start(g_rk.watch_room, now); g_rk.after_on = true;
                std::fprintf(stderr, "[net] ranked: another PC reports a FAILED end of match %u (a desync or a session failure after this PC's end): NOT confirmed: score uploads refused while in room %llu\n",
                             g_rk.watch_match, (unsigned long long)g_rk.watch_room);
            } else std::fprintf(stderr, "[net] ranked: match %u: %s: score uploads allowed\n", g_rk.watch_match,
                                w == jrk::Watch::Allow ? "every other PC reports a clean end" : "no failure reported by the other PC(s) within the wait");
            rk_hold(g.phase.load() == Phase::Running);
        }
    }
    {   // ENHANCEMENT (test15): the refusal after an unconfirmed ranked end lasts for that room (FIX test15 review H1: no time limit there) or no room
        const bool was = g_rk.after_on;
        uint8_t ql = 0;   // FIX (test15 review round 2, R2-H1): the Quit reports of the refusal's match
        if (g_rk.after_on && g_rk.after.quit_need) { std::lock_guard<std::mutex> lk(g.pump.mutex()); ql = g_rk_reps.quit_of(g_rk.after.quit_match); }
        g_rk.after_on = g_rk.after.poll(st == 2 ? room : 0, now, st == 2 ? members : 99, ql);
        if (g_rk.after.released_by_leave)
            std::fprintf(stderr, "[net] ranked: room %llu now shows the other player gone (%d member(s)): the opponent left: score uploads allowed (the game's own disconnect result)\n",
                         (unsigned long long)room, members);
        if (g_rk.after.released_by_quit)
            std::fprintf(stderr, "[net] ranked: room %llu: the other PC(s) report they quit before the KO (quit reports %02X): the opponent quit: score uploads allowed (the game's own disconnect result)\n",
                         (unsigned long long)(st == 2 ? room : 0), (unsigned)ql);
        if (was != g_rk.after_on) rk_hold(g.phase.load() == Phase::Running);
    }
    {   // FIX (test14 field): the gate holds only in a native room; a host that will offer 1 vs 1 holds its start from the second player on, not only
        // once its link is planned (a Cross in that window started a 2 vs 2, or a 2 vs 2 / 1 vs 1 mismatch)
        g_one_in_room = st == 2 && room ? 1 : 0;
        jsp1::PreOpen po;
        po.link_open = g_nat.link; po.phase_off = g.phase.load() == Phase::Off && !g.mux.is_open(); po.in_room = st == 2 && room != 0; po.owner = own != 0;
        po.want = want; po.link_allowed = rpol.link; po.given_up = room == g_nat.given_up; po.one_given_up = room == g_one_giveup_room;
        // FIX (test15): never 1 vs 1 in a room seen as a Rank Match room (the ranked fight is the game's own; g_one_link leaves it out too)
        // FIX (test15 review L1): only with the ranked rules acting (JSP_ROLLBACK_RANKED=1): with it off this is the test14 behaviour
        po.offer = po.in_room && po.owner && !po.link_open && !(g_rk.on && jrk::effective(g_rk.rk.kind, g_rk.detect) == jrk::Kind::Ranked) ? one_offer() : jsp1::TWO;
        const int pb = jsp1::pre_block(po) ? 1 : 0;
        if (pb && !g_one_pre_block.load()) std::fprintf(stderr, "[net] 1v1: native room %llu has its second player: the start waits until the rollback link has the other PC's answer\n", (unsigned long long)room);
        g_one_pre_block = pb; g_one_pre_room = pb ? room : 0;
    }
    if (g_nat.link && g.phase.load() == Phase::Off && !g.mux.is_open()) {   // closed by someone else (jsp_net_lobby_close): not reopened in this room
        log("native room", "the rollback link was closed by the lobby API: not reopened in this room");
        g_nat.given_up = g_nat.room; g_nat.link = false; g_nat.room = 0; g_nat.away_since = 0; g_nat.rearm_at = 0;
        return;
    }
    if (g_nat.link) {
        if (st == 2 && room == g_nat.room && members >= 2) g_nat.away_since = 0;
        else if (!g_nat.away_since) g_nat.away_since = now;
        // FIX (a brief room-view gap ended a live fight): during a running match a brief matching2 reading (a re-psn hiccup) must not end a live fight: 10 s there (the rollback link's own
        // disconnect timer ends a match whose peer is really gone first); 1 s between matches, as before.
        const uint64_t away_ms = g.phase.load() == Phase::Running ? 10000 : 1000;
        if (g_nat.away_since && now - g_nat.away_since >= away_ms) {
            g_close_peer_left = st == 2 && room == g_nat.room;
            native_close(st != 2 ? "this game left the native room" : room != g_nat.room ? "this game is in another native room" : "the other player left the native room");
            return;
        }
        // ENHANCEMENT (4-player online): the room's player count changed outside a fight (a join before the first fight, a leave between matches): the link is planned
        // again for the new count (a new rendezvous; 2 left = the 2-player path). FIX: with JSP_ROLLBACK_MAX_PLAYERS 2, a link opened at 2 members whose room grew
        // to 3-4 is closed (it would take over a fight of more humans than it has slots); the room gets no rollback until it is back to 2 in another room.
        const bool running = g.phase.load() == Phase::Running;
        if (!g_nat.away_since && st == 2 && room == g_nat.room && !running && g_hud_idle >= kHudIdleFrames) {
            // FIX (a 4-copy run): debounced: the new count must hold kReplanDebounceMs (players join one by one: 2 -> 3 -> 4 re-planned twice, one attempt failed visibly)
            const bool differs = jsp4::replan(g_nat.players, want, running, mp) || (mp == 2 && members > 2);
            if (!differs) g_nat.replan_since = 0;
            else if (!g_nat.replan_since) g_nat.replan_since = now;
            // FIX (review): the last session refused on a slot mismatch (the claim guessed the member order wrong): plan again, now from the records that fight filled
            if (g_nat.replan_next && g.phase.load() == Phase::Ended) {
                // FIX (review, optional item): a count refusal while the room's member count still makes the planned number of players (the records, not the
                // room, disagreed): no new plan can differ, so the link stays and native_maintain re-arms the next match as before (counted as a bad match)
                if (g_nat.replan_count && want == g_nat.players && !differs) {
                    g_nat.replan_next = false; g_nat.replan_count = false;
                    log("native room", "the fight's player count did not match the plan, but the room's member count is unchanged: the link stays, the next match is armed as before");
                    native_maintain(now);
                    return;
                }
                g_nat.replan_next = false; g_nat.replan_count = false;
                native_close("the battle slots or the player count did not match the plan: planning again from the room's records");
                g_nat.seen_room = room; g_nat.seen_since = now; g_nat.seen_players = want; g_nat.tries = 0; g_nat.retry_at = 0;
                return;
            }
            if (differs && now - g_nat.replan_since >= kReplanDebounceMs) {
                g_nat.replan_since = 0;
                const std::string why = mp == 2 ? std::string("the room has more than 2 players (JSP_ROLLBACK_MAX_PLAYERS is 2)")
                                                : "the room now makes " + std::to_string(want) + " rollback players (was " + std::to_string(g_nat.players) + ")";
                native_close(why.c_str());
                // FIX (review): never given up for good: with JSP_ROLLBACK_MAX_PLAYERS 2 a room of 3 gets no link (link_players 0) and opens again once it is back to 2
                g_nat.seen_room = room; g_nat.seen_since = now; g_nat.seen_players = want; g_nat.tries = 0; g_nat.retry_at = 0;
                return;
            }
        }
        if (!g_nat.away_since) native_maintain(now);
        return;
    }
    if (g.phase.load() != Phase::Off || g.mux.is_open()) return;   // a link of the lobby API: not ours
    if (st != 2 || !want || !room || room == g_nat.given_up) { if (st != 2 || room != g_nat.seen_room) g_nat.seen_room = 0; return; }
    if (!rpol.link) {   // ENHANCEMENT (test14): a ranked room with JSP_ROLLBACK_RANKED off: no link (the other PC's rendezvous gives up; the game's own netcode plays)
        if (g_rk.off_said != room) { g_rk.off_said = room; std::fprintf(stderr, "[net] native room %llu: %s\n", (unsigned long long)room, jrk::off_text()); }
        return;
    }
    if (rpol.full_room && jrk::size_unknown(max) && g_rk.size_said != room) {   // FIX (test15 review L6): once per room
        g_rk.size_said = room; std::fprintf(stderr, "[net] native room %llu: %d member(s): %s\n", (unsigned long long)room, members, jrk::size_unknown_text());
    }
    if (rpol.full_room && !jrk::room_ready(members, max)) {   // ENHANCEMENT (test15): a ranked link opens only when the room is full (pair rooms, 2v2 at 4)
        if (g_rk.full_said != room) { g_rk.full_said = room; std::fprintf(stderr, "[net] native room %llu: %d of %d: %s\n", (unsigned long long)room, members, max, jrk::full_text()); }
        return;
    }
    // ENHANCEMENT (test13, 3-4 players): after a player left the menu's link, no new plan while the room still has the old count (the leaver is still in it)
    {
        const jspm4::Gate lg = jspm4::leave_gate(g_nat_leave, room, want, now);
        if (lg == jspm4::Gate::Hold) return;
        if (lg == jspm4::Gate::Release) {
            g_nat.tries = 0; g_nat.seen_players = want; g_nat.seen_since = now;   // a new plan for the players who stay: its own 3 tries, after the usual settle
            log("native room", "the player who left is out of the room (or the wait is over): planning the link for " + std::to_string(want) + " players");
            return;
        }
    }
    if (room != g_nat.seen_room) { g_nat.seen_room = room; g_nat.seen_since = now; g_nat.seen_players = want; g_nat.tries = 0; g_nat.retry_at = 0; return; }
    if (want != g_nat.seen_players) { g_nat.seen_players = want; g_nat.seen_since = now; return; }   // ENHANCEMENT (4-player online): a join or a leave restarts the wait
    // two members for half a second (a join in progress settles). ENHANCEMENT (4-player online): 3-4 wait until the room is full (the setting's count or the room's
    // own size) for half a second, or its count held kRoomSettleMs (players join one by one; the coordinator's test: a 4-room otherwise opened at 2)
    const bool full = want == mp || (max > 0 && members >= max);
    const uint64_t settle = mp == 2 || want == 2 || full ? 500 : kRoomSettleMs;   // 2 members: as before (a later join re-plans)
    if (now - g_nat.seen_since < settle || now < g_nat.retry_at) return;
    if (g_hud_idle < kHudIdleFrames) return;   // never during a fight: the open resets the fight hash (jsp_net_lobby.h contract)
    int claim = -1; std::vector<std::string> expect;
    if (want > 2) {   // ENHANCEMENT (4-player online): the slot claim: the record index when the room's records are exact, else the member order (jsp4::room_claim)
        jsp4::RoomView rv; uint8_t com[4] = {1, 1, 1, 1}; uint16_t me = 0;
        if (jsp_native_room_read(rv.member, com, &me)) for (int i = 0; i < 4; i++) rv.com[i] = com[i] != 0;
        const jsp4::Claim cl = jsp4::room_claim(rv, me, members, &claim);
        if (cl == jsp4::Claim::Unknown) {   // FIX (review): never silent: the wait is logged, and after 10 s it is on the menu notice too
            if (now - g_nat.claim_said >= 5000) {
                g_nat.claim_said = now; std::fprintf(stderr, "[net] native room %llu: %d players, waiting: %s\n", (unsigned long long)room, want, jsp4::claim_text(cl));
                if (now - g_nat.seen_since > 10000) g_rdv.waiting("Rollback: waiting for this player's place in the room.", "The fight uses the game's own connection if it starts before this is known.");
            }
            return;
        }
        std::fprintf(stderr, "[net] native room %llu: slot claim by %s (member %u, records %u/%u/%u/%u)\n", (unsigned long long)room, jsp4::claim_text(cl), (unsigned)me,
                     (unsigned)rv.member[0], (unsigned)rv.member[1], (unsigned)rv.member[2], (unsigned)rv.member[3]);
        g_rk.plan_claim = std::string(jsp4::claim_text(cl)) + " (member " + std::to_string((unsigned)me) + ", records " + jseat::records_text(rv) + ")";   // FIX (test17, diagnostics)
        if (peer[0]) expect.push_back(rollback_name(peer));   // ASSUMPTION: patch 7924 names only the first other member; the others stay unnamed in a give-up text
    }
    // ENHANCEMENT (test14): the link takes the rules of the room's kind now, for its whole life (set before the pump thread starts; conn_close clears them)
    g_rk.link = rkind == jrk::Kind::Ranked; g_rk.lp = rpol; g_rk.rearm_said = false; g_rk_decides.store(rpol.host_decides); g_rk_agree.store(rpol.agree);
    g_rk.link_room = room; g_rk.link_players = want;   // ENHANCEMENT (test15): for the end's room check (jrk::room_left)
    native_open(room, own != 0, want, claim, expect);
    if (!g_nat.link) { g_rk.link = false; g_rk.lp = jrk::Policy(); g_rk_decides.store(false); g_rk_agree.store(false); }   // not opened (a refusal before conn_open): no rules left behind
    if (g_nat.link && g_rk.link)
        log("ranked", "rollback link for a ranked room (JSP_ROLLBACK_RANKED=1, EXPERIMENTAL): one fight, no after-match menu, the host decides go / cancel before Start, the takeover arms once the other PC's session is connected");
    if (g_nat.link && g_rk.link && want > 2)   // FIX (test17, diagnostics): the first line of the seat block of this link
        std::fprintf(stderr, "[net] ranked seats: room %llu (this PC was in room %llu before it), %d players, slot claim by %s; the places are agreed from the builder's records at the fight start\n",
                     (unsigned long long)room, (unsigned long long)g_rk.prev_room, want, g_rk.plan_claim.c_str());
}
// A newer match of the other side was seen (the pump's match_peek): follow it while this side is armed or waiting. An ended match follows only on a link that
// re-arms by itself (native); a start-up or lobby link that ended stays ended (unchanged) unless jsp_net_match_begin arms it.
void match_poll()
{
    const uint32_t j = g.match_jump.load();
    if (j <= g.match_k) return;
    // FIX (review R1): a session this PC refused on the player count or the places (replan_next) waits for the fight to end and the re-plan; following another
    // PC's next match here would arm it into the same fight (native_maintain holds for the same reason)
    if (g_nat.replan_next) return;
    if (g_rk.link && !g_rk.lp.rearm) return;   // ENHANCEMENT (test14, Ranked Match): no re-arm on a ranked link (native_maintain), not even following the other PC
    const Phase ph = g.phase.load();
    if (ph == Phase::Off || ph == Phase::Running || (ph == Phase::Ended && !g_nat.link)) return;
    if (ph == Phase::Ended && g_nat.away_since) return;   // leaving the native room: native_poll closes the link
    // FIX (test13 integration review 1): never arm the next match under this PC's open after-match menu (native_maintain holds the same way); a
    // decline from the other PC closes the prompt first (Act::PeerOff), then this follows
    { std::lock_guard<std::mutex> lk(g.pump.mutex()); if (g.flow.hold()) return; }
    log("rematch", "the other player is at match " + std::to_string(j) + " (this side " + std::to_string(g.match_k) + "): following");
    if (match_arm(j)) g_nat.rearm_at = 0;
}

// ---- ENHANCEMENT (post-game / pick, JSP_ROLLBACK_PICK=1, default 0): after the match --------------------------------------------------------------------------------
// After a normal match end on a native-room link (end_with -> Flow::match_over) every PC shows the prompt over the game's end screen: Fight again, Select
// character, Circle = Leave (the 2-player choice is jspg::Agreement; 3..4 players jspf::GroupAgreement). The game reads an empty pad while it is up. Then:
//   Fight again / Select character: the port presses Cross locally (every 700 ms, the player's own presses pass through) until the room page is seen for 1 s
//     (an update target of the room scene ran in the last 500 ms and no fight HUD for 1.5 s; jsp_net_native.cpp); then "in the room" goes out with the pick.
//     Select character: each player picks on its own PC in the port's picker (fighter / support / the host's team mode); JSP_PICK_NATIVE_PAGE=1 lets the host
//     use the game's own Battle settings page instead (an injected Square; the pick is read from its own pick block R+0x08 / +0x0C when the room is back).
//     ENHANCEMENT (JSP_PICK_NATIVE_SELECT=1, default 0; it replaces JSP_PICK_NATIVE_PAGE): EVERY player picks on that page, the game's own character
//     select (portraits, cursor, Support): jsps::PageStep (jsp_net_pick_page.h). The pick is sent unlocked while the page is up and locked when the
//     player is back in the room; only then does this PC's "in the room" flag go out, so the host's start waits for every page to close. The port's
//     list picker stays the fallback (the page did not open). TODO-MAPPING (P1..P4 of the pick-select design notes).
//     When every pick is agreed and every player is in the room, the host's port presses Cross ("Go to battle") every 2.5 s until the fight HUD runs (60 s).
//     The joiners press their Ready Cross once (JSP_PICK_JOIN_READY: 0 never, 1 once, 2 every 5 s until the fight).
//   Leave (or no choice in time): the link closes; the leaver's room is given up (no new link in it), the others keep theirs (native pairing re-plans).
// The roster write itself runs at the battle builder (jsp_net_native.cpp, jsp_pick_build_enter) from jsp_pick_pair below.
// TODO-MAPPING (U3, U4, U7: the owner gate of Square, the screens between the fight and the room, the joiner's Ready): every press here is a guess until the
// mapping run; JSP_PICK_SKIP=0 turns the auto-skip off (the players press through by hand), JSP_PICK_HOST_START=0 the host's start presses.
std::atomic<int> g_pk_capture{0};            // 1: the prompt / picker holds port 0 (the game reads an empty pad)
std::atomic<uint32_t> g_pk_edges{0};         // buttons newly pressed while captured (taken by pick_frame)
std::atomic<uint32_t> g_pk_press{0};         // an injected press, OR-ed into port 0 ...
std::atomic<uint64_t> g_pk_press_until{0};   // ... until this GetTickCount64()
std::atomic<int> g_pk_block{0};              // 1: the host's Cross is swallowed (room page, a pick round runs, the start is not safe yet: Flow::block_start)
std::atomic<uint64_t> g_pk_square_t{0};      // FIX (mapping run U4): when the player last pressed Square, or Circle on a free pad (GetTickCount64)
void (*g_pk_prev_pad)(uint32_t, uint16_t*, uint16_t*, uint16_t*) = nullptr;
constexpr uint16_t kBtnCross = jspd::kBtnCross, kBtnCircle = jspd::kBtnCircle, kBtnSquare = jspd::kBtnSquare, kBtnUp = jspd::kBtnUp, kBtnDown = jspd::kBtnDown,
                   kBtnLeft = jspd::kBtnLeft, kBtnRight = jspd::kBtnRight;
// The pad filter (patch 6501, port 0): never while a match runs (the rollback owns the fight's input).
void pick_pad(uint32_t port, uint16_t* b, uint16_t* lx, uint16_t* ly)
{
    // ENHANCEMENT (layout B review): installed after the online menus' filter, so it runs first: their held-button mask applies here too
    if (jsp_online_menu_pad_first) jsp_online_menu_pad_first(port, b, lx, ly);
    if (port == 0 && g.phase.load() != Phase::Running) {
        // capture: the prompt / picker holds the pad; block: no "Go to battle" before every PC committed the picks (by hand, AUTO_ONLINE or a press),
        // and no injected press either; else the injected press (jspd::pad_gate, host-tested)
        static uint16_t prev = 0;
        const uint64_t now = GetTickCount64();
        const jspd::PadOut o = jspd::pad_gate(*b, &prev, g_pk_capture.load() != 0, jspd::own_block(g_pk_block.load() != 0, jsp_native_page_seen_ms(), now), (uint16_t)g_pk_press.load(), now < g_pk_press_until.load(),
                                                jspd::stick_dirs(*lx, *ly));
        if (o.edges & kBtnSquare) g_pk_square_t = now;   // FIX (mapping run U4): the player's own Square (Battle settings): no notice-box Cross for a while
        // FIX (desk review, pick6): the player's own Circle on a free pad (leaving the room opens the game's own confirmation over the room page): no
        // notice-box Cross for a while either, so the port never answers that box for the player. Circle inside the prompt (captured) is the prompt's.
        if (!o.centre && (o.edges & kBtnCircle)) g_pk_square_t = now;
        if (o.centre) { if (o.edges) g_pk_edges.fetch_or(o.edges); *lx = 128; *ly = 128; }
        *b = o.buttons;
    }
    if (g_pk_prev_pad) g_pk_prev_pad(port, b, lx, ly);
}
void pick_pad_install()
{
    if (!pick_on()) return;
    g_pk_prev_pad = g_cellpad_filter; g_cellpad_filter = pick_pad;
    std::fprintf(stderr, "[net] postgame: on (JSP_ROLLBACK_PICK=1, EXPERIMENTAL): after a native-room match the prompt, the pick and the roster write run\n");
}
int pk_setting(const char* key, int def) { char b[16] = {}; return jsp_setting_get(key, b, sizeof b) && b[0] >= '0' && b[0] <= '9' ? std::atoi(b) : def; }
void pk_press(uint16_t btn, uint64_t now, uint64_t hold) { g_pk_press = btn; g_pk_press_until = now + hold; }

enum class PkDrive { Off, Prompt, ToRoom, Room, Start, Manual };
struct PkUi {
    PkDrive drive = PkDrive::Off;
    int sel = 0, prow = 0, page = 0;   // prompt row; picker row; native-page step (JSP_PICK_NATIVE_PAGE)
    bool leave_ask = false, joined = false, start_failed = false;
    bool room_seen = false;                    // the room page was reached in this round's drive (for the notice-box Cross when it goes by hand)
    uint64_t since = 0, press_t = 0, room_since = 0, page_t = 0, page_back = 0, start_t = 0;
    jspd::BoxCross box;                        // FIX (mapping run U4): the room page reached, then hidden (a notice box over it): since when, Crosses sent, loading seen
    jsps::PageStep ps;                         // ENHANCEMENT (JSP_PICK_NATIVE_SELECT=1): this PC's step on the game's own Battle settings page
    uint32_t ps_f = 0xFFFFFFFFu, ps_s = 0xFFFFFFFFu;   // the pick block last read on the page (raw)
    uint32_t ps_blk[14] = {};                  // R+0x08..+0x3C before the Square (the log of what the page changed: TODO-MAPPING P3)
    uint32_t ps_of = 0, ps_os = 0, ps_o2c = 0; // the pick block (raw fighter / support, word +0x2C) when the page last opened: unchanged at the lock = not saved
    uint64_t ps_unsaved_t = 0;                 // test8: when the page closed with nothing saved (the notice shows for 6 s)
    size_t fi = 0, si = 0; jspk::TeamChoice team = jspk::CHOICE_ROOM;   // the picker's values (FIX test13 review L3: the Teams row, reset every round)
    std::vector<uint16_t> fighters, supports;       // Random first, then the stock fighter list (0x00756C64); supports: Random, ids only with JSP_PICK_SUPPORT_IDS=1
    std::string notice; uint64_t notice_until = 0;
} g_pk;
const char* pk_drive_name(PkDrive d)
{
    return d == PkDrive::Off ? "off" : d == PkDrive::Prompt ? "prompt" : d == PkDrive::ToRoom ? "to the room" : d == PkDrive::Room ? "in the room" : d == PkDrive::Start ? "starting" : "by hand";
}
void pk_drive(PkDrive d) { if (g_pk.drive == d) return; std::fprintf(stderr, "[net] postgame: %s -> %s\n", pk_drive_name(g_pk.drive), pk_drive_name(d)); g_pk.drive = d; g_pk.since = GetTickCount64(); g_pk.press_t = 0; }
void pk_lists(PkUi& u)
{
    if (!u.fighters.empty()) return;
    uint32_t stock[64]; size_t ns = 0;
    for (; ns < 64; ns++) {   // the select screen's stock list: 32-bit ids ending in -1 (jsp_roster.cpp), in the select screen's order
        stock[ns] = vm_read32(0x00756C64u + 4u * (uint32_t)ns);
        if (stock[ns] == 0xFFFFFFFFu) break;
    }
    uint16_t ids[80];
    u.fighters.assign(ids, ids + jspf::picker_fighters(stock, ns, ids, 80));   // Random, then the named ids only
    // TODO-MAPPING (U1b): the support's units in the room records (an id 200+ or an index); until the mapping run only Random (the room's own support) is offered
    if (pk_setting("JSP_PICK_SUPPORT_IDS", 0) == 1) u.supports.assign(ids, ids + jspf::picker_supports(ids, 80));
    else u.supports.assign(1, jspk::kRandom);
}
size_t pk_index(const std::vector<uint16_t>& v, uint16_t id) { for (size_t i = 0; i < v.size(); i++) if (v[i] == id) return i; return 0; }
jspk::Pick pk_current(const PkUi& u)
{
    jspk::Pick p; p.fighter = u.fighters.empty() ? jspk::kRandom : u.fighters[u.fi]; p.support = u.supports.empty() ? jspk::kRandom : u.supports[u.si];
    jspk::set_choice(p, u.team); return p;
}
bool pk_plausible(uint32_t a) { return a >= 0x10000u && a < 0xF0000000u && !(a & 3); }

void pick_frame()
{
    if (!pick_on()) return;
    pk_art_start();   // ENHANCEMENT (after-match menu art): once, in the background
    PkUi& u = g_pk;
    if (g.phase.load() == Phase::Running) {   // the match owns the frame: no pump-mutex lock here, nothing drawn, nothing pressed
        if (u.drive != PkDrive::Off) pk_drive(PkDrive::Off);
        g_pk_capture = 0; g_pk_press_until = 0; g_pk_block = 0;
        if (!g.pk_key.empty()) { g.pk_key.clear(); g.pk = jpskin::View(); redraw(); }
        return;
    }
    const uint64_t now = GetTickCount64(), nm = now_ms();
    const uint32_t edges = g_pk_edges.exchange(0);
    const unsigned long long rs = jsp_native_room_seen_ms();
    const bool fight_now = g_hud_idle < 5, room_now = rs && now - rs < 500 && g_hud_idle >= kHudIdleFrames;
    // ENHANCEMENT (test15 tester request, owner: default off): JSP_MENU_AUTO=1 lets the port press through the screens, the host's start, the joiner's
    // Ready and the notice boxes for the players (test15's behaviour); off (the default), the players press themselves (jsp_menu_auto.h)
    static const bool menu_auto = [] { char b[8] = {}; return jsp_setting_get(jma::kKey, b, sizeof b) && jma::on(b); }();
    static const jma::Presses mp = jma::presses(menu_auto, pk_setting("JSP_PICK_SKIP", 1), pk_setting("JSP_PICK_HOST_START", 1), pk_setting("JSP_PICK_JOIN_READY", 2));
    static const int skip = mp.skip, host_start = mp.host_start, join_ready = mp.join_ready, native_page_set = pk_setting("JSP_PICK_NATIVE_PAGE", 0);
    static const bool box_cross = mp.box;
    { static bool said = false; if (!said) { said = true; std::fprintf(stderr, "[net] postgame: automatic menu presses %s (%s=%s)\n", menu_auto ? "on" : "off: the players press through the screens and the room",
                                                                       jma::kKey, menu_auto ? "1" : "0, the default"); } }
    static const bool native_sel = [] { char b[8] = {}; return jsp_setting_get(jsps::kKey, b, sizeof b) && jsps::key_on(b); }();
    static const int native_page = native_sel ? 0 : native_page_set;   // JSP_PICK_NATIVE_SELECT=1 replaces the host-only page
    bool page_give_up = false;
    jspf::Act act = jspf::Act::None;
    bool open = false, host = false, picking = false, start_ok = false, rematch = false, capture = false, block = false, room_teams = true; int nplayers = 2;
    jspg::Reason pg_reason = jspg::R_NONE;   // ENHANCEMENT (test13): why the prompt decided Leave (the 3-4 player leave rule, jspm4::leave_wait_applies)
    std::string outcome_text, round_status; jspg::View v; int lock_secs = -1;
    std::vector<std::string> who;   // one line per player's pick (Select character), for everyone to see
    jpskin::View pn;
    {
        std::lock_guard<std::mutex> lk(g.pump.mutex());
        jspf::Flow& f = g.flow;
        open = f.is_open();
        if (open) {
            act = f.poll(nm);
            host = f.host(); rematch = f.rematch_round();
            const bool pg_open = f.postgame().on() && f.postgame().outcome() == jspg::PENDING;
            if (pg_open && u.drive != PkDrive::Prompt) { pk_drive(PkDrive::Prompt); u.sel = 0; u.leave_ask = false; }
            if (act == jspf::Act::Rematch || act == jspf::Act::CharSelect) {
                pk_drive(PkDrive::ToRoom); u.room_since = 0; u.room_seen = false; u.page = 0; u.joined = false; u.start_failed = false; u.prow = 0;
                pk_lists(u);
                const jspk::Pick m = f.round().mine();
                u.fi = pk_index(u.fighters, m.fighter); u.si = pk_index(u.supports, m.support); u.team = jspk::choice_of(m);   // the room's teams: Flow resets it every round
                u.ps.stop(); u.ps_f = u.ps_s = 0xFFFFFFFFu;
                if (native_sel && act == jspf::Act::CharSelect) {   // the page step: its deadline is the round's own (idle lock + wait: then the round is lost anyway)
                    jsps::Cfg pc; pc.deadline_ms = (uint64_t)jspk::idle_ms_from(std::getenv(jspk::kIdleKey)) + jspk::kWaitMs;
                    u.ps.start(now, pc);
                    std::fprintf(stderr, "[net] postgame: Select character on the game's own page (JSP_PICK_NATIVE_SELECT=1), %llu s to be back in the room\n", (unsigned long long)(pc.deadline_ms / 1000));
                }
            }
            outcome_text = f.postgame().outcome_text();
            pg_reason = f.postgame().reason(); nplayers = f.players();
            // the prompt's input
            if (u.drive == PkDrive::Prompt && pg_open) {
                const jspg::View pv = f.postgame().view(u.sel, nm);
                if (!pv.locked) {
                    if (u.leave_ask) { if (edges & kBtnCross) f.choose(jspg::LEAVE, nm); else if (edges & kBtnCircle) u.leave_ask = false; }
                    else {
                        // FIX (test7 runs): Up did not bring the cursor back in two runs (cause not found; Down worked). With two rows, Up and
                        // Down each move to the other row (the menu wraps, like the game's own lists), so either press always gets back.
                        if (edges & (kBtnUp | kBtnDown)) u.sel = u.sel == 0 ? 1 : 0;
                        if (edges & kBtnCross) f.choose(u.sel == 0 ? jspg::REMATCH : jspg::CHARSELECT, nm);
                        if (edges & kBtnCircle) u.leave_ask = true;
                    }
                }
                capture = true;
            }
            // to the room, then in the room
            if (u.drive == PkDrive::ToRoom || u.drive == PkDrive::Manual) {
                if (room_now) { if (!u.room_since) u.room_since = now; if (now - u.room_since >= 1000) { pk_drive(PkDrive::Room); u.room_seen = true; if (!u.ps.active()) f.in_room(true); } }
                else u.room_since = 0;
            }
            picking = f.picking() && !rematch;
            if (u.drive == PkDrive::Room && u.ps.active()) {   // ENHANCEMENT (JSP_PICK_NATIVE_SELECT=1): the game's own page, picking or already auto-locked
                const unsigned long long pg = jsp_native_page_seen_ms();
                const uint32_t R = vm_read32(0x0095839Cu);
                jsps::In pi; pi.now = now; pi.room_now = room_now; pi.page_now = pg && now - pg < 500; pi.fight_now = fight_now;
                // FIX (test8 mapping run): Circle = Back leaves the page without writing the pick block (only Start = Finish writes it)
                // +0x2C went 0 -> FFFFFFFF on every page finished with Start in the mapping run (map3, both PCs) and stayed 0 on a Back: one more sign
                pi.saved = !pk_plausible(R) || vm_read32(R + jspk::kOffSelfFighter) != u.ps_of || vm_read32(R + jspk::kOffSelfSupport) != u.ps_os ||
                           vm_read32(R + 0x2Cu) != u.ps_o2c;
                pi.own_locked = !f.picking() || f.round().locked_of(f.round().me());
                const jsps::Out po = u.ps.step(pi);
                static const bool sup_ids = pk_setting("JSP_PICK_SUPPORT_IDS", 0) == 1;
                auto read_block = [&](jspk::Pick* p) {   // this PC's own pick block (U1a: u32 BE at R+0x08 / +0x0C); true = it changed since the last read
                    *p = pk_current(u);
                    if (!pk_plausible(R)) return false;
                    const uint32_t rf = vm_read32(R + jspk::kOffSelfFighter), rsp = vm_read32(R + jspk::kOffSelfSupport);
                    bool odd = false;
                    jsps::read_pick(rf, rsp, [](int id) { return jnames::fighter_name(id) != nullptr; },
                                    [](int id) { return sup_ids && id != jnames::kSupportStub && jnames::support_name(id) != nullptr; }, &p->fighter, &p->support, &odd);
                    jspk::set_choice(*p, u.team);   // no team row on the page (U8): this round's start choice, the room's teams (test13)
                    if (rf == u.ps_f && rsp == u.ps_s) return false;
                    if (odd) std::fprintf(stderr, "[net] postgame: page pick block fighter %08X support %08X: a fighter the port does not know, sent as Random\n", rf, rsp);
                    u.ps_f = rf; u.ps_s = rsp;
                    return true;
                };
                if (po.square) {
                    if (pk_plausible(R)) for (uint32_t k = 0; k < 14; k++) u.ps_blk[k] = vm_read32(R + 0x08u + 4u * k);
                    pk_press(kBtnSquare, now, 150); u.press_t = now;
                    std::fprintf(stderr, "[net] postgame: Square for the Battle settings page (%s, try %d)\n", host ? "host" : "joiner", u.ps.squares());
                }
                if (po.retry) std::fprintf(stderr, "[net] postgame: the Battle settings page did not open or closed at once: Square again\n");
                if (po.opened) {
                    if (pk_plausible(R)) { u.ps_of = vm_read32(R + jspk::kOffSelfFighter); u.ps_os = vm_read32(R + jspk::kOffSelfSupport); u.ps_o2c = vm_read32(R + 0x2Cu); }
                    std::fprintf(stderr, "[net] postgame: Battle settings page open (%s%s)\n", host ? "host" : "joiner", u.ps.opens() > 1 ? ", again" : "");
                }
                if (po.unsaved) {
                    u.ps_unsaved_t = now;
                    std::fprintf(stderr, "[net] postgame: the Battle settings page closed with the pick block unchanged (Back, or nothing finished with Start): pick not saved, Square opens it again\n");
                }
                if (po.closed) std::fprintf(stderr, "[net] postgame: Battle settings page closed: back in the room\n");
                if (po.read_live) {
                    jspk::Pick p;
                    if (read_block(&p) && f.picking()) {
                        f.submit(p, false);
                        std::fprintf(stderr, "[net] postgame: page pick: fighter %03X support %03X (choosing)\n", p.fighter, p.support);
                    }
                }
                if (po.lock) {
                    jspk::Pick p;
                    read_block(&p);
                    const bool took = f.picking() && f.submit(p, true);
                    const jspk::Pick m = f.round().mine();
                    std::fprintf(stderr, "[net] postgame: pick locked from the Battle settings page: fighter %03X support %03X (%s)%s\n", m.fighter, m.support,
                                 jspk::team_mode_text(jspk::agreed_mode(&m)), took ? "" : " (it was locked already: the round's idle lock or a script)");
                    if (pk_plausible(R)) {   // TODO-MAPPING (P3): what else the page changed in this PC's own pick block (the stage / music words on a joiner)
                        std::string d;
                        for (uint32_t k = 0; k < 14; k++) {
                            const uint32_t w = vm_read32(R + 0x08u + 4u * k);
                            if (w != u.ps_blk[k]) { char b[48]; std::snprintf(b, sizeof b, " +%02X %08X->%08X", 0x08u + 4u * k, u.ps_blk[k], w); d += b; }
                        }
                        std::fprintf(stderr, "[net] postgame: own pick block after the page:%s\n", d.empty() ? " unchanged" : d.c_str());
                    }
                    f.in_room(true);
                }
                if (po.fallback) {
                    std::fprintf(stderr, "[net] postgame: the Battle settings page did not open: the port picker instead\n");
                    f.in_room(true);
                }
                if (po.give_up) { std::fprintf(stderr, "[net] postgame: not back in the room from the Battle settings page in time: leaving the round (the room stays)\n"); page_give_up = true; }
                lock_secs = u.ps.seconds_left(now);
                if (lock_secs < 0 && f.picking()) { const int s = f.round().seconds_left(nm); if (s >= 0 && s <= 30) lock_secs = s; }
            } else if (u.drive == PkDrive::Room && picking) {
                if (native_page == 1 && host && u.page != 9) {
                    // TODO-MAPPING (U3/U4): does Square on the room page open Battle settings for the owner, and does the room page's update stop while it is open?
                    // If the room page never goes away within 5 s, the port picker takes over (page 9).
                    if (u.page == 0 && now - u.room_since >= 1500) { pk_press(kBtnSquare, now, 150); u.page = 1; u.page_t = now; std::fprintf(stderr, "[net] postgame: Square for the Battle settings page\n"); }
                    else if (u.page == 1) { if (!room_now) u.page = 2; else if (now - u.page_t > 5000) { u.page = 9; std::fprintf(stderr, "[net] postgame: the Battle settings page did not open: the port picker instead\n"); } }
                    else if (u.page == 2) {
                        if (!room_now) u.page_back = 0;
                        else if (!u.page_back) u.page_back = now;
                        else if (now - u.page_back >= 1000) {   // back in the room: the host's own pick block (U1a: u32 BE at R+0x08 / +0x0C)
                            const uint32_t R = vm_read32(0x0095839Cu);
                            jspk::Pick p;
                            if (pk_plausible(R)) { const uint32_t pf = vm_read32(R + jspk::kOffSelfFighter), ps = vm_read32(R + jspk::kOffSelfSupport); if (pf <= 0xFFFF) p.fighter = (uint16_t)pf; if (ps <= 0xFFFF) p.support = (uint16_t)ps; }
                            // FIX (test13 review L3): JSP_ONLINE_TEAMS=together used to force Together here; the players' room teams stand instead
                            // (this path runs only in a rollback room's pick round; nothing else reads the key)
                            char t[16] = {};
                            if (jsp_setting_get("JSP_ONLINE_TEAMS", t, sizeof t) && t[0])
                                std::fprintf(stderr, "[net] postgame: JSP_ONLINE_TEAMS=%s is IGNORED: the teams chosen in the room stand\n", t);
                            jspk::set_choice(p, u.team);
                            f.submit(p, true); u.page = 3;
                            std::fprintf(stderr, "[net] postgame: host's pick from the Battle settings page: fighter %03X support %03X (%s)\n", p.fighter, p.support, jspk::team_mode_text(jspk::agreed_mode(&p)));
                        }
                    }
                } else {   // the port picker: Up / Down row, Left / Right value, Cross locks (Ready)
                    const int rows = host ? 3 : 2;
                    bool changed = false;
                    if (edges & kBtnUp) u.prow = (u.prow + rows - 1) % rows;
                    if (edges & kBtnDown) u.prow = (u.prow + 1) % rows;
                    const int dir = (edges & kBtnRight) ? 1 : (edges & kBtnLeft) ? -1 : 0;
                    if (dir) {
                        auto step = [dir](size_t i, size_t n) { return n ? (i + (dir > 0 ? 1 : n - 1)) % n : 0; };
                        if (u.prow == 0) u.fi = step(u.fi, u.fighters.size());
                        else if (u.prow == 1) u.si = step(u.si, u.supports.size());
                        else if (u.prow == 2) u.team = jspk::next_choice(u.team, dir, f.room_teams());   // an explicit choice for this round only
                        changed = true;
                    }
                    if (changed) f.submit(pk_current(u), false);
                    if (edges & kBtnCross) { const jspk::Pick p = pk_current(u); f.submit(p, true); std::fprintf(stderr, "[net] postgame: pick locked: fighter %03X support %03X (%s)\n", p.fighter, p.support, jspk::team_mode_text(jspk::agreed_mode(&p))); }
                    capture = f.picking();
                    lock_secs = f.round().seconds_left(nm);
                }
            }
            if (f.pick_on() && !rematch)
                for (int p = 0; p < f.players(); p++) who.push_back(jspf::pick_line(p, f.me(), f.round().pick_of(p), f.round().locked_of(p)));
            start_ok = f.start_ok(); nplayers = f.players(); room_teams = f.room_teams();
            // FIX (review): the host's own Cross on the room page cannot start the fight before every PC committed the round (by hand, in the
            // by-hand drive, with JSP_PICK_HOST_START=0); outside the room it stays free (the auto-skip and the player go through the screens with it).
            // TODO-MAPPING (U4): relies on the room-page targets (JSP_PICK_ROOM_TG) being seen while the room page is up.
            block = f.block_start() && (room_now || u.drive == PkDrive::Room || u.drive == PkDrive::Start);
            round_status = f.pick_on() ? f.round().status() : "";
            if (u.drive == PkDrive::Prompt) v = f.postgame().view(u.sel, nm);
            g_pick_active = f.active() ? 1 : 0;
        } else g_pick_active = 0;
    }
    // what happens next (outside the pump mutex: native_close joins the pump thread)
    if (act != jspf::Act::None) std::fprintf(stderr, "[net] postgame: %s (%s)\n", jspf::act_name(act), outcome_text.c_str());
    if (act == jspf::Act::LeaveGiveUp || act == jspf::Act::LeaveClose || act == jspf::Act::Lost || act == jspf::Act::Froze || act == jspf::Act::PeerFroze) {
        const bool self = act == jspf::Act::LeaveGiveUp;   // FIX (pick7): a freeze (here or there) closes the link without giving the room up
        u.notice = act == jspf::Act::Froze ? "This game stopped for a minute: the rollback link was closed"
                 : act == jspf::Act::PeerFroze ? (nplayers > 2 ? "A player left or their game stopped responding: back to the room" : "The other player left or their game stopped responding: back to the room")
                 : act == jspf::Act::Lost ? round_status : self ? "Match left: press Circle in the room to go back to the lobby" : outcome_text;
        u.notice_until = now + 6000;
        pk_drive(PkDrive::Off); g_pk_capture = 0; u.ps.stop();
        if (g_nat.link) {
            const uint64_t room = g_nat.room;
            native_close(self ? "post-game: this player left" : "post-game: the round ended without this link");
            // FIX (test15 field): with 2 players this PC's own Leave no longer gives the room up (jspm4::leave_gives_room_up): the room is paired again
            // (fresh tries: this link worked), so a fight that still starts in it is rollback with the 1 vs 1 agreement, never the delay 2 vs 2
            if (jspm4::leave_gives_room_up(nplayers, act)) g_nat.given_up = room;
            else if (jspm4::leave_pairs_again(nplayers, act)) { g_nat.tries = 0; log("native room", "post-game leave: the room is paired again while this game is still in it (rollback and 1 vs 1 stay)"); }
            // ENHANCEMENT (test13, 3-4 players): another player chose to go (or its game froze / its window closed): the room goes on for the others, and the
            // link is planned again for them once the leaver is out of the room (native_poll, jspm4::leave_gate; at most jspm4::kLeaveWaitMs)
            else if (jspm4::leave_wait_applies(nplayers, act, pg_reason)) {
                g_nat_leave = jspm4::leave_wait(room, nplayers, now);
                std::fprintf(stderr, "[net] postgame: a player left the %d-player link (%s): back to the room; the link is planned again once the room's player count "
                             "changes (at most %llu s; after that the plan counts every member still in the room, the one who left included)\n", nplayers, jspf::act_name(act),
                             (unsigned long long)(jspm4::kLeaveWaitMs / 1000));
            }
        }
        open = false;
    }
    if (page_give_up) {   // ENHANCEMENT (JSP_PICK_NATIVE_SELECT=1): still on the page at the round's deadline: this PC leaves the round, the room stays
        u.ps.stop();
        u.notice = "Too long on the character select: the rollback link was closed"; u.notice_until = now + 8000;
        pk_drive(PkDrive::Off); g_pk_capture = 0; capture = false;
        if (g_nat.link) native_close("post-game: still on the Battle settings page at the round's deadline");
        open = false;
    }
    if (act == jspf::Act::PeerOff) {   // FIX (pick7): the other PC opened no prompt for this match: the game goes on as with the switch off
        u.notice = nplayers > 2 ? "Another player's after-match menu is off: continue in the game" : "The other player's after-match menu is off: continue in the game"; u.notice_until = now + 6000;
        pk_drive(PkDrive::Off); g_pk_capture = 0; capture = false;
    }
    if (!open && u.drive != PkDrive::Off) pk_drive(PkDrive::Off);
    if (act == jspf::Act::Rematch || act == jspf::Act::CharSelect) { u.notice = outcome_text; u.notice_until = now + 3000; }
    // presses
    if (u.drive == PkDrive::ToRoom && skip && !room_now && now - u.press_t >= 700) { pk_press(kBtnCross, now, 120); u.press_t = now; }
    if (u.drive == PkDrive::ToRoom && now - u.since > 45000) {   // TODO-MAPPING (U4): no room page seen: the player goes on by hand
        pk_drive(PkDrive::Manual); u.notice = "Press Cross to go back to the room"; u.notice_until = now + 15000;
    }
    if (u.drive == PkDrive::Room && host && start_ok && host_start && !u.start_failed) { pk_drive(PkDrive::Start); u.start_t = now; }
    if (jspd::join_ready(join_ready, u.drive == PkDrive::Room && !u.ps.active(), host, picking, room_now, &u.joined, now, u.press_t)) { pk_press(kBtnCross, now, 150); u.press_t = now; }   // TODO-MAPPING (U7)
    if (u.drive == PkDrive::Start) {
        if (now - u.start_t > 60000) { u.start_failed = true; pk_drive(PkDrive::Manual); u.notice = "Could not start the next fight: press Cross in the room to start it"; u.notice_until = now + 15000; }
        else if (room_now && now - u.press_t >= 2500) { pk_press(kBtnCross, now, 150); u.press_t = now; }
    }
    // FIX (mapping run U4, map1): after a match the game opens notice boxes over the room ("You got a new title.", "You got a new player icon.", one OK
    // button) a moment AFTER the room page is up. While one is open the room page's update targets do not run (room_now false) and the game waits for
    // Cross: the host's start presses (room_now only) never came and the box stayed for the whole 60 s (both copies, matches 2 and 3). So once the room
    // was reached, a room page hidden for 2.5 s with no fight drawn gets one Cross a second (at most 8 in a row; again after the room shows). Not after
    // the player's own Square in the last 30 s (their Battle settings page), not while the picker holds the pad, not on the host's native-page steps.
    // The fight's own loading (the host's "Go to battle" worked) also hides the room page: once the online loading scene ran after the room was reached,
    // no more Crosses this round (BoxCross::loading; a Cross there could skip a screen on one PC only).
    if (box_cross) {   // jspd::BoxCross (host-tested); JSP_MENU_AUTO off: the player closes the box
        jspd::BoxIn bi;
        bi.reached = jspd::box_reached(u.drive == PkDrive::Room || u.drive == PkDrive::Start, u.drive == PkDrive::Manual, u.room_seen);   // FIX (review N1)
        bi.room_now = room_now; bi.fight_now = fight_now; bi.capture = capture; bi.blocked = block && open; bi.room_since = u.room_since; bi.loading_seen = jsp_native_loading_seen_ms();
        bi.own_page = (native_page == 1 && host && (u.page == 1 || u.page == 2)) || u.ps.on_page() || now - g_pk_square_t.load() < 30000;
        int back_n = 0;
        const jspd::BoxCross::Out bo = u.box.step(bi, now, u.press_t, &back_n);
        if (bo == jspd::BoxCross::BACK) std::fprintf(stderr, "[net] postgame: room page back after %d Cross(es) on a box over it\n", back_n);
        else if (bo == jspd::BoxCross::PRESS) {
            pk_press(kBtnCross, now, 120); u.press_t = now;
            if (u.box.away_n == 1) std::fprintf(stderr, "[net] postgame: the room page is hidden (a notice box over it?): Cross to close it\n");
        }
    }
    // the next fight is drawn: only once the room was reached (the ended fight's HUD may still be drawn behind the prompt and the first presses)
    if (fight_now && (u.drive == PkDrive::Room || u.drive == PkDrive::Start)) pk_drive(PkDrive::Off);
    if (u.drive == PkDrive::Off && u.ps.state() != jsps::St::OFF) u.ps.stop();   // ENHANCEMENT (JSP_PICK_NATIVE_SELECT=1): the page step ends with the drive
    g_pk_capture = capture && u.drive != PkDrive::Off ? 1 : 0;
    g_pk_block = block && open ? 1 : 0;
    // the drawing (ENHANCEMENT, after-match menu art: the game's own end-of-fight menu look and wording, jsp_pick_skin.h). The game's words:
    // "Fight again" (its end-of-fight menu), "Select character", "Battle Character" / "Support Character" (the room), "Leave the room?" (its
    // own confirm). Buttons are the game's glyphs in its guide strip, not words.
    using jpskin::Guide; using jpskin::Line;
    // JSP_MENU_AUTO off: the host's start is by hand; once every PC is in the room with the picks agreed (the start block lets its Cross through) the room
    // band (or the locked Character Select window) says so, for as long as it holds
    const char* const kReadyByHand = jma::kReadyByHand;
    const bool host_ready_by_hand = jma::host_ready_by_hand(host_start, host, start_ok, u.drive == PkDrive::Room, u.ps.active());
    if (u.drive == PkDrive::Prompt) {
        if (u.leave_ask && !v.locked && v.outcome == jspg::PENDING) {
            pn.kind = jpskin::DIALOG; pn.title = "Leave the match?"; pn.rows = { { pk_word("BUT_017", "Leave"), "" } }; pn.sel = 0;
            pn.lines = { Line{ "You will return to the room.", jpskin::GREY }, Line{ "Press Circle there to go back to the lobby.", jpskin::GREY } };
            pn.guide = { Guide{ jpart::PG_CROSS, -1, pk_word("BUT_017", "Leave") }, Guide{ jpart::PG_CIRCLE, -1, pk_word("BUT_013", "Back") } };
        } else {
            // the rows say what the game's own end-of-fight menu says (PAU_011, PAU_009)
            // Title Case like the game's own plates ("Pause Menu", "Main Menu")
            pn.kind = jpskin::MENU; pn.title = "Match Over"; pn.rows = { { pk_word("PAU_011", "Fight again"), "" }, { pk_word("PAU_009", "Re-select character(s)"), "" } };
            pn.sel = v.sel <= 1 ? v.sel : -1;
            pn.chosen = v.mine != jspg::NONE;   // this PC has chosen: the cursor settles on its row, the other row is dimmed
            pn.lines.push_back(Line{ v.status, jpskin::WHITE });
            if (!v.peer_line.empty()) pn.lines.push_back(Line{ v.peer_line, jpskin::GREY });
            if (!v.countdown.empty()) pn.lines.push_back(Line{ v.countdown, jpskin::AMBER });
            // the guide offers what the input above still takes: both until this PC chose; then only Circle (Leave), until both chose
            if (!v.locked && v.outcome == jspg::PENDING) {
                if (pn.chosen) pn.guide = { Guide{ jpart::PG_CIRCLE, -1, pk_word("BUT_017", "Leave") } };
                else pn.guide = { Guide{ jpart::PG_CROSS, -1, pk_word("BUT_000", "Confirm") }, Guide{ jpart::PG_CIRCLE, -1, pk_word("BUT_017", "Leave") } };
            }
        }
    } else if (u.drive == PkDrive::Room && capture) {
        pn.kind = jpskin::MENU; pn.title = "Character Select"; pn.sel = u.prow; pn.room = true;   // the game's own header for this screen
        pn.rows = { { "Battle Character", jspf::fighter_text(pk_current(u).fighter) }, { "Support Character", jspf::support_text(pk_current(u).support) } };
        if (host) {   // what jspk::roster_apply makes of the mode (humans in join order): 2 players: 1 + 1 or 2 against the COMs; 3: 2 + 1 (with a COM); 4: 2 + 2.
            // Written with the P numbers of the pick lines below (jspf::pick_line: P1 = the first to join).
            // FIX (test13): the room's teams by default every round (jspk::ROOM), or the host's explicit Versus / Together for this round
            pn.rows.push_back({ "Teams", jspk::choice_text(room_teams || u.team != jspk::CHOICE_ROOM ? u.team : jspk::CHOICE_VERSUS, nplayers) });
        }
        pn.lines.push_back(Line{ round_status, jpskin::WHITE });
        if (!host) pn.lines.push_back(Line{ "Teams: the host decides", jpskin::GREY });
        for (const std::string& l : who) pn.lines.push_back(Line{ l, jpskin::GREY });
        if (lock_secs >= 0 && lock_secs <= 30) pn.lines.push_back(Line{ "Your pick locks in " + std::to_string(lock_secs) + " s", jpskin::AMBER });
        pn.guide = { Guide{ jpart::PG_LEFT, jpart::PG_RIGHT, "Change" }, Guide{ jpart::PG_CROSS, -1, "Ready" } };   // "Ready": the game's own room word (BUT_067)
    } else if (u.drive == PkDrive::Room && u.ps.active()) {   // ENHANCEMENT (JSP_PICK_NATIVE_SELECT=1): one line over the game's own page, nothing that covers it
        // test8: the game writes the page's pick only on Start (Finish); Circle (Back) discards it
        pn.band = u.ps.on_page() && u.ps.state() != jsps::St::SQUARE
                ? "Choose your fighter, then press Start to finish"   // the same for host and joiner (which stage wins is not proven)
                : u.ps.unsaved() ? (now - u.ps_unsaved_t < 6000 ? "Your pick was not saved: press Square to open it again, then finish with Start"
                                                                 : "Press Square to choose your fighter, then finish with Start")
                : "Opening the character select...";
        if (lock_secs >= 0) pn.band += " - " + std::to_string(lock_secs) + " s left";
        pn.room = true;   // room bands: top left, under the room's header
    } else if (u.drive == PkDrive::Room && !who.empty() && !(native_page == 1 && host && picking && u.page != 9)) {   // locked: everyone's picks until the fight
        pn.kind = jpskin::MENU; pn.title = "Character Select"; pn.room = true;   // the same window, settled: same place and width
        pn.lines.push_back(Line{ round_status, jpskin::WHITE });
        for (const std::string& l : who) pn.lines.push_back(Line{ l, jpskin::GREY });
        if (host_ready_by_hand) pn.lines.push_back(Line{ kReadyByHand, jpskin::AMBER });   // JSP_MENU_AUTO off: in the window, never under it
    } else if (u.drive == PkDrive::ToRoom) pn.band = (rematch ? pk_word("PAU_011", "Fight again") : pk_word("PAU_009", "Re-select character(s)")) + jma::to_room_tail(skip);
    else if (u.drive == PkDrive::Room) { pn.band = native_page == 1 && host && picking && u.page != 9 ? "Choose on the Battle settings page, then come back to the room" : host_ready_by_hand ? kReadyByHand : round_status; pn.room = true; }
    else if (u.drive == PkDrive::Start) { pn.band = "Starting the next fight..."; pn.room = true; }   // room bands: top left, under the room's header
    if (now < u.notice_until && (pn.band.empty() || u.drive == PkDrive::Off || u.drive == PkDrive::Manual)) pn.band = u.notice;
    const std::string key = pn.key();
    const bool shown = pn.kind != jpskin::NONE || !pn.band.empty();
    if (key != g.pk_key || (shown && !jsp_overlay_active())) {
        if (pn.kind != jpskin::NONE && (pn.kind != g.pk.kind || pn.title != g.pk.title)) g.pk_open_ms = now;   // a new window: its fade-in
        g.pk_key = key; g.pk = pn; redraw();
    } else if (pn.kind != jpskin::NONE && now - g.pk_open_ms < 200) redraw();   // the fade-in's frames
    else if (g_pk_art.load(std::memory_order_acquire) && ((pn.kind != jpskin::NONE && g.pk_pic_key.rfind('f', 0) == 0) || (!pn.band.empty() && g.pk_band_key.rfind('f', 0) == 0) || (!pn.guide.empty() && g.pk_guide_key.rfind('f', 0) == 0)))
        redraw();   // the game's art arrived while shown: painted again with it
}

}  // namespace

// The Training readout (jsp_game.cpp) asks before it draws: 1 while the message line or a status badge is on the shared overlay layer.
extern "C" int jsp_net_overlay_held(void) { return g_layer_held.load() ? 1 : 0; }
// ENHANCEMENT (layout B): the online menus closed the shared layer: what this glue had up (badge, ping, message line) is drawn again by
// native_poll. Nothing up: nothing to draw (a redraw would close the layer the port menu draws its line on). Any thread.
extern "C" void jsp_net_overlay_released(void) { if (g_layer_held.load()) g_menu_yield = true; }
// ENHANCEMENT (layout B): the after-match art when this glue read it (JSP_ROLLBACK_PICK=1), so the online menus keep one copy. Any thread.
extern "C" const jpart::Art* jsp_net_pick_art(void) { return g_pk_art.load(std::memory_order_acquire); }
// The lobby start (decide_env: JSP_ROLLBACK=1 with no role key, NC_NATIVE): the Training / Arcade / Model Viewer files run outside its sessions (jsp_game.cpp jsp_session_on).
extern "C" int jsp_net_boot_lobby(void) { return g_boot_lobby.load() ? 1 : 0; }

extern "C" int jsp_mods_net_build(uint32_t stock, uint32_t* out);   // jsp_mods.cpp: the build word with the mod set folded in; 0 = refused

extern "C" void jsp_net_game_install(void)
{
    if (!env_on("JSP_ROLLBACK")) return;
    // ENHANCEMENT (mods, D40): two peers must run the same gameplay mod set. The set's digest is folded into the build word both sides
    // compare (Hello/Propose BuildMismatch, the re-psn room filter); with no gameplay digest it is exactly build_id(). Gameplay mods that
    // were listed but not all applied refuse rollback here, before any socket opens (jsp_mods.cpp logs why).
    uint32_t net_build = 0;
    if (!jsp_mods_net_build(build_id(), &net_build)) { std::fprintf(stderr, "[net] rollback refused: %s: off\n", jmods::kModsNotAsListed); return; }
    // FIX (test14 review): the sound barrier's switches change when the CRI threads' work lands relative to the ticks, so they are folded into the build word
    // too (jsp_fs_idle.h fold_build: the defaults leave it as it is). Two PCs with different values are refused with the version message instead of
    // desyncing without a reason. The values are read here once and stay fixed for the run.
    {
        const jfi::Mode fm = fs_mode(); const bool wake = ps3_lwcond_wake_on() != 0; const int cpt = cri_per_tick();
        const uint32_t folded = jfi::fold_build(net_build, fm, wake, cpt);
        if (folded != net_build) std::fprintf(stderr, "[net] sound barrier switches not at their defaults (%s): build word %08x -> %08x (the other PCs need the same values)\n",
                                              jfi::switch_text(fm, wake, cpt).c_str(), net_build, folded);
        net_build = folded;
    }
    // FIX (test16 review, should-fix c): the loader barrier and the snapshot site rule's idle-site wait, folded the same way (jrg::fold_guard_build; defaults: unchanged).
    // JSP_SNAPSHOT_SITE_IDLE is read as jsp_snapshot.cpp reads it (the environment).
    {
        const char* si = std::getenv("JSP_SNAPSHOT_SITE_IDLE"); const bool site_idle = !(si && si[0] == '0'); const bool ld = loader_wait_on();
        const uint32_t folded = jrg::fold_guard_build(net_build, ld, site_idle);
        if (folded != net_build) std::fprintf(stderr, "[net] rollback guard switches not at their defaults (JSP_NET_LOADER_WAIT=%d JSP_SNAPSHOT_SITE_IDLE=%d): build word %08x -> %08x (the other PCs need the same values)\n",
                                              ld ? 1 : 0, site_idle ? 1 : 0, net_build, folded);
        net_build = folded;
    }
    g_net_build = net_build;
    jsp_sound_preload_install();   // FIX (test8 sound-barrier hitches): before the guest opens the sound archive; the barrier (fs_wait) is unchanged
    {   // ENHANCEMENT (rollback bench): no socket, no handshake; armed at once, the first fight tick starts the local stress session (start_bench)
        char bb[8] = {};
        if (jsp_setting_get(jpno::kKeyBench, bb, sizeof bb) && jpno::flag_on(bb)) {
            g.bench = jpno::bench_depth(bb);
            if (!g.bench) { std::fprintf(stderr, "[net] JSP_ROLLBACK_BENCH must be 1 to 8: off\n"); return; }
            g.phase = Phase::Armed;
            load_feed();
            install_all(std::make_integer_sequence<int, sizeof k_ents / sizeof k_ents[0]>());
            SceneTimer::install();
            std::fprintf(stderr, "[net] rollback bench armed: depth %d, build %08x, hooks installed (play a fight against the CPU)\n", g.bench, net_build);
            return;
        }
    }
    if (g_boot_lobby.load()) {   // ENHANCEMENT (lobby): rollback-capable, no session: the hooks only (Phase::Off); jsp_net_lobby_open opens a session at runtime
        install_process_wide();
        {   // ENHANCEMENT (native-room pairing): on unless JSP_ROLLBACK_NATIVE is 0 (only here: the start-up role paths and the bench never pair with the game's room)
            char nb[8] = {};
            g_nat.on = !(jsp_setting_get("JSP_ROLLBACK_NATIVE", nb, sizeof nb) && nb[0] && !jpno::flag_on(nb));
            // FIX (EU disc guard): the native fight takeover knows the US 1.00 addresses only; other discs get the menu notice instead of a broken pairing
            if (g_nat.on && !jsp_native_fight_supported()) { g_nat.on = false; note_off(jpno::Refusal::NativeUsOnly); }
            std::fprintf(stderr, "[net] native-room pairing: %s (JSP_ROLLBACK_NATIVE)\n", g_nat.on ? "on: a rollback link opens when the game's own Online Battle room has 2 players" : "off");
            rk_install(g_nat.on);   // ENHANCEMENT (test14, Ranked Match): the room kind observer, JSP_ROLLBACK_RANKED, the score upload hold
        }
        std::fprintf(stderr, "[net] rollback lobby: build %08x, hooks installed, no session until the lobby opens one\n", net_build);
        std::fprintf(stderr, "[net] status badge: %s\n", g.badge_on ? "on" : "off");
        return;
    }
    // The start-up role (play_settings.txt keys, validated before main() by jpno::resolve_env) -> the same connection code as the lobby (conn_open).
    char b[96] = {};
    const bool have_listen = jsp_setting_get("JSP_ROLLBACK_LISTEN", b, sizeof b) && b[0];
    char j[96] = {};
    const bool have_join = jsp_setting_get("JSP_ROLLBACK_JOIN", j, sizeof j) && j[0];
    char via[24] = {}, role[24] = {}, relay[8] = {};
    Conn c;
    c.repsn = jsp_setting_get(jpno::kKeyVia, via, sizeof via) && jps::ieq(via, "repsn");
    if (c.repsn) {
        jsp_setting_get(jpno::kKeyRole, role, sizeof role);
        c.host = jps::ieq(role, "host");
        c.relay = jsp_setting_get(jpno::kKeyRelay, relay, sizeof relay) && jpno::flag_on(relay);
        c.port = have_listen ? (uint16_t)std::atoi(b) : 0;   // a fixed UDP port is optional (firewalls); 0 = any
        char rm[32] = {};   // ENHANCEMENT (Discord Join): JSP_ROLLBACK_ROOM = that room, not the oldest
        if (!c.host && jsp_setting_get("JSP_ROLLBACK_ROOM", rm, sizeof rm) && rm[0]) c.room = std::strtoull(rm, nullptr, 10);
    } else {
        if (have_listen == have_join) { std::fprintf(stderr, "[net] BUG: the start decision (jpno::resolve_env) let JSP_ROLLBACK=1 through without exactly one role key: off\n"); return; }   // unreachable: a lobby or refused before main()
        c.host = have_listen;
        if (c.host) c.port = (uint16_t)std::atoi(b);
        else if (!parse_endpoint(j, c.join)) { std::fprintf(stderr, "[net] JSP_ROLLBACK_JOIN is not IP:PORT: off\n"); note_off(jpno::Refusal::BadJoin); return; }
    }
    std::string why; jpno::Refusal code = jpno::Refusal::None;
    if (!conn_open(c, &why, &code)) { std::fprintf(stderr, "[net] %s: off\n", why.c_str()); note_off(code); conn_close(); return; }   // nothing installed, as before
    install_process_wide();
    std::fprintf(stderr, "[net] rollback opt-in: %s, build %08x, hooks installed\n", g.host ? "host" : "client", g.caps.build);
    std::fprintf(stderr, "[net] status badge: %s\n", g.badge_on ? "on" : "off");
}

// ---- ENHANCEMENT (lobby): the runtime API (jsp_net_lobby.h). Main thread only. ----------------------------------------------------------------------------------
extern "C" int jsp_net_lobby_open(const JspLobbyCfg* cfg)
{
    auto refuse = [](const std::string& w) { g_lobby_why = w; std::fprintf(stderr, "[net] lobby open refused: %s\n", w.c_str()); return 0; };
    if (!g_installed) return refuse(g.bench ? "the rollback bench is running (JSP_ROLLBACK_BENCH)" : "rollback is not on in this session (JSP_ROLLBACK=1 at start, not refused)");
    if (!cfg) return refuse("no configuration");
    const Phase ph = g.phase.load();
    if (ph == Phase::Handshake || ph == Phase::Armed || ph == Phase::Running) return refuse("a session is already open: close it first");
    if ((cfg->role != JSP_LOBBY_HOST && cfg->role != JSP_LOBBY_JOIN) || (cfg->via != JSP_LOBBY_DIRECT && cfg->via != JSP_LOBBY_REPSN)) return refuse("unknown role or connection");
    Conn c; c.host = cfg->role == JSP_LOBBY_HOST; c.repsn = cfg->via == JSP_LOBBY_REPSN; c.relay = cfg->allow_relay != 0; c.port = cfg->port;
    if (!c.repsn) {
        if (c.host && !c.port) return refuse("the host needs a UDP port from 1 to 65535");
        if (!c.host && (!cfg->join || !jpno::valid_join(cfg->join) || !parse_endpoint(cfg->join, c.join))) return refuse("the host address is IP:port, for example 192.0.2.10:36200");
    } else if (!c.host) c.room = cfg->room;
    // ENHANCEMENT (mods, D40): a gameplay archive copy opened since start that differs: no new session (the pump checks it again before the Hello)
    if (const char* w = jmods::rollback_gate(jsp_mods_copy_mismatch() != 0)) return refuse(std::string("rollback refused: ") + w);
    if (ph == Phase::Ended || g.mux.is_open()) conn_close();   // an ended match's link (or a start-up one) is replaced
    if (g_nat.link) { g_nat.given_up = g_nat.room; g_nat.link = false; g_nat.room = 0; g_nat.away_since = 0; g_nat.rearm_at = 0; }   // ENHANCEMENT (native-room pairing): the caller's link replaces ours
    reset_match();   // includes the fight hash reset: the session arms on the NEXT fight's anchor (see the contract in jsp_net_lobby.h)
    std::string why; jpno::Refusal code = jpno::Refusal::None;
    if (!conn_open(c, &why, &code)) { conn_close(); return refuse(why); }
    g_lobby_why.clear();
    std::fprintf(stderr, "[net] lobby open: %s over %s, build %08x\n", g.host ? "host" : "client", c.repsn ? "re-psn" : "direct IP", g.caps.build);
    return 1;
}

extern "C" void jsp_net_lobby_close(void)
{
    const Phase ph = g.phase.load();
    if (ph == Phase::Off && !g.mux.is_open() && !g.ended_ms) return;
    if (g.bench) return;   // the bench has no connection; it ends with F9
    if (ph == Phase::Running) {
        g.sess.abort("left the lobby"); end_with("Left the lobby", true);   // the peer is told by the session's disconnect
        // FIX (test15 review round 2, R2-L3): a ranked end report end_with queued (a Quit: the other PC gets the win) leaves before conn_close stops the pump
        // and wipes it: one copy now, then a few pump passes (the pump repeats it every 100 ms). Ranked links only (g_rk_tx_left is never set otherwise).
        bool rk_tx = false;
        { std::lock_guard<std::mutex> lk(g.pump.mutex());
          if (g_rk.link && g_rk_tx_left > 0 && g.link && g.plan_ready) { for (const PeerSlots& r : g.plan.remotes) g.link->send(r.peer, g_rk_tx_buf, jrk::kReportLen); rk_tx = true; } }
        if (rk_tx) Sleep(250);
    }
    else if (ph == Phase::Handshake || ph == Phase::Armed) {
        {   // the peer is told by a handshake Cancel (host) or leave (client); before the plan exists there is nobody to tell (the re-psn room is left by conn_close)
            std::lock_guard<std::mutex> lk(g.pump.mutex());
            if (g.plan_ready) { if (g.host && g.mh) g.mh->cancel(); else if (!g.host && g.mc) g.mc->leave(); }
        }
        if (g.plan_ready) Sleep(100);   // ASSUMPTION: one pump pass (10 ms) and a retransmit chance are enough for that message to leave before the socket closes
    }
    log("lobby closed", "");
    conn_close();
}

extern "C" const char* jsp_net_lobby_reason(void) { return g_lobby_why.c_str(); }
extern "C" int jsp_net_lobby_phase(void) { return (int)g.phase.load(); }

// ---- ENHANCEMENT (same-link rematch): the match API (jsp_net_lobby.h). Main thread only. ----------------------------------------------------------------------------
extern "C" int jsp_net_match_begin(void)
{
    if (!g_installed || g.bench) return 0;
    const Phase ph = g.phase.load();
    if (ph == Phase::Off || ph == Phase::Running) return 0;
    bool ready; { std::lock_guard<std::mutex> lk(g.pump.mutex()); ready = g.plan_ready; }
    if (!ready) return ph == Phase::Handshake ? 1 : 0;   // still meeting the other player: its first match arms by itself; an ended (failed) meeting has no link
    if (ph == Phase::Ended) { if (!match_arm(std::max(g.match_k + 1, g.match_jump.load()))) return 0; g_nat.rearm_at = 0; }
    if (g.fresh_gate) { g.fresh_gate = false; jsp_fight_hash_reset_fight(); g.hud_seen = 0; g.hud_seen_set = false; }   // the caller's contract: from the menus, the last fight is gone
    return 1;
}
extern "C" void jsp_net_match_end(void)
{
    if (!g_installed || g.bench) return;
    const Phase ph = g.phase.load();
    if (ph == Phase::Running) { g.sess.abort("match ended"); end_with("Match ended", true); return; }   // the other player is told by the session's disconnect
    if (ph != Phase::Handshake && ph != Phase::Armed) return;
    {
        std::lock_guard<std::mutex> lk(g.pump.mutex());
        if (!g.plan_ready) return;   // still meeting the other player: there is no match to end yet
        if (g.host && g.mh) g.mh->cancel(); else if (!g.host && g.mc) g.mc->leave();   // the other side is told (handshake Cancel / leave)
    }
    g.phase = Phase::Ended; g.last_end_ok = true;
    log("match ended", "before it started (jsp_net_match_end); the link stays");
}
extern "C" unsigned jsp_net_match_index(void) { return g.match_k; }

// ---- ENHANCEMENT (post-game / pick, JSP_ROLLBACK_PICK=1): for jsp_net_native.cpp (the builder hook, versus_apply, the AUTO_ONLINE steps) --------------------------------
extern "C" int jsp_pick_enabled(void) { return pick_on() ? 1 : 0; }
// The pair the coming build applies (jspf::Flow::pair); 0 = none (the native roster stands). Any thread (the builder runs on a guest thread).
extern "C" int jsp_pick_pair(jspf::PairOut* out)
{
    if (!pick_on() || !out) return 0;
    std::lock_guard<std::mutex> lk(g.pump.mutex());
    return g.flow.pair(out) ? 1 : 0;
}
// 1 while a pair is active (versus_apply stays out of the teams then). A plain atomic read: versus_apply runs on every room / loading scene update.
extern "C" int jsp_pick_active(void) { return g_pick_active.load(); }
// ---- ENHANCEMENT (test14, online 1 vs 1; jsp_net_1v1.h): for jsp_net_native.cpp (the builder hooks, the start gate) and lane G's room tag ----
// The agreed mode of the open link (0 / 1). The builder runs on a guest thread: under the pump mutex, as jsp_pick_pair.
// FIX (review 4): lock-free (the mirrors), so an online build at the defaults takes no pump mutex. A 1 vs 1 that ends by itself (the joiner's hold) ends here too.
extern "C" int jsp_online_1v1_applied(void)
{
    if (g_one_mode.load() != (int)jsp1::ONE) return 0;
    const unsigned long long u = g_one_until.load();
    return !u || now_ms() < u ? 1 : 0;
}
extern "C" int jsp_online_1v1_fight_mode(void) { return jsp_online_1v1_applied() ? 1 : 2; }
// The host's start must wait (atomics only: the pad gate runs on every pad read).
// FIX (review L2): the mirrors in a defined order, pre-plan, plan, then the link's own block: the writers set the next block before they clear the
// one before it (conn_open sets the plan block, then native_poll clears the pre-plan one; the plan's end sets g_one_block, then clears the plan
// block), so a read in this order never sees all three clear in a hand-off.
int one_block_kind_now()
{
    const bool in = g_one_in_room.load() != 0;
    const bool pre = g_one_pre_block.load() != 0;
    const bool plan = g_one_plan_block.load() != 0;
    const bool link = g_one_block.load() != 0;
    const bool cool = now_ms() < g_one_cool.load();
    return jsp1::block_kind(in, plan, pre, cool, link);
}
extern "C" int jsp_online_1v1_block_start(void) { return one_block_kind_now() ? 1 : 0; }
// FIX (review 2, 1): which block. 2 (the cooldown, or a 1 vs 1 link still planning: no link could check the fight) holds every Cross; 1 (the open
// link's own wait: both links are open and the start check refuses a mismatch on both PCs) lets the Leave-room box's Cross through.
// FIX (test14 field): only in a native room, and the pre-plan block holds as a planning one does (jsp1::block_kind)
extern "C" int jsp_online_1v1_block_kind(void) { return one_block_kind_now(); }
// FIX (review L3): in a native room with a 1 vs 1 link open or planned: the pre-plan block, the plan block, or an open link offering 1 vs 1 (host)
extern "C" int jsp_online_1v1_gate_live(void)
{
    if (!g_one_in_room.load()) return 0;
    return g_one_pre_block.load() || g_one_plan_block.load() || g_one_offer_now.load() == 1 ? 1 : 0;
}
extern "C" int jsp_online_1v1_role(void) { return g_one_role.load(); }
// FIX (review 5): what this PC offers as host: the open link's fixed offer, else JSP_ONLINE_1V1 / JSP_ONLINE_MODE now (no link yet). 1 = 1 vs 1, 2 = 2 vs 2.
extern "C" int jsp_online_1v1_room_mode(void) { const int o = g_one_offer_now.load(); return o > 0 ? o : one_offer() == jsp1::ONE ? 1 : 2; }
// FIX (pick8 in-game run s1a, test path only): the drive's press pick_pad adds to port 0 right now (0: none), for the AUTO_ONLINE autopilot's pad
// filter, which pick_pad calls after its own decision (jspd::autopilot_pad). Any thread.
extern "C" int jsp_pick_pressing(void)
{
    if (g.phase.load() == Phase::Running) return 0;   // pick_pad is inert while a match runs
    return jspd::live_press(g_pk_capture.load() != 0, g_pk_block.load() != 0, (uint16_t)g_pk_press.load(), GetTickCount64() < g_pk_press_until.load());
}
// FIX (test11 field, room 77: the host closed its window at the after-match menu; the joiner heard nothing for 8 s, then "left or the connection was
// lost"). Re-done in test13 from the parked lane D:\jsp-t12-quit with the fixes of its review (D:\jsp-audit\test12\REVIEW-QUIT.md 1a / 1b / 2) and the
// 3-4 player send. main.cpp calls this when the window closes, before ps3_host_quit. With the after-match menu up (prompt or pick round), this PC's
// Leave and a "gone" hello go out at once, here, under the pump mutex, to every peer of the menu (menu_send, as pump_tick sends them), and Flow::quitting
// makes this PC's poll inert, so the game thread cannot close the link first. The pump thread (tick 100 ms) then resends them (the hello every 1 s, the
// prompt's message every 250 ms) while ps3_host_quit's grace (PS3_QUIT_GRACE_MS, 3 s) keeps the process alive; the short sleep below is only a margin
// for the first datagrams to leave the socket. A fight in progress is left to the session's own disconnect. JSP_PICK_QUIT_TELL=0: as before (nothing).
extern "C" void jsp_net_quitting(void)
{
    g_net_quit.store(true);   // FIX (test16 review): the loader barrier stops waiting (any phase)
    if (!g_installed || g.bench || !pick_on() || !pick_quit_tell_on()) return;
    bool told = false; int n = 2;
    {
        std::lock_guard<std::mutex> lk(g.pump.mutex());
        if (g.link && g.flow.is_open()) {
            const uint64_t t = now_ms();
            told = g.flow.quitting(t); n = g.flow.players();
            if (told) g.flow.pump(t, menu_send);   // REVIEW-QUIT 1a: at once, not on the pump thread's next tick
        }
    }
    if (!told) return;
    std::fprintf(stderr, "[net] postgame: the window is closing: the other player%s told this PC left\n", n > 2 ? "s are" : " is");
    Sleep(120);
}
// AUTO_ONLINE steps (test tooling): the prompt's choice (1 Fight again, 2 Select character, 3 Leave) and the pick (ids, 1 = together, 1 = lock). 1 = taken.
extern "C" int jsp_pick_choose(int choice)
{
    if (!pick_on() || choice < jspg::REMATCH || choice > jspg::LEAVE) return 0;
    std::lock_guard<std::mutex> lk(g.pump.mutex());
    return g.flow.choose((jspg::Choice)choice, now_ms()) ? 1 : 0;
}
extern "C" int jsp_pick_submit(unsigned fighter, unsigned support, int together, int lock)
{
    if (!pick_on() || fighter > 0xFFFF || support > 0xFFFF) return 0;
    std::lock_guard<std::mutex> lk(g.pump.mutex());
    if (!g.flow.picking()) return 0;
    // FIX (test13): together 0 = the room's teams (the default), 1 = Together, 2 = Versus (an explicit choice for this round)
    jspk::Pick p; p.fighter = (uint16_t)fighter; p.support = (uint16_t)support;
    jspk::set_choice(p, together == 1 ? jspk::CHOICE_TOGETHER : together == 2 ? jspk::CHOICE_VERSUS : jspk::CHOICE_ROOM);
    return g.flow.submit(p, lock != 0) ? 1 : 0;
}

// Called by jsp_online.cpp's boot when the online files and --psnr have been applied; EnvInit reports through the same rendezvous.
extern "C" void jsp_net_env_part(int part) { g_rv.arrive(part, decide_env); }

// ENHANCEMENT (display only): the two lines of the refused-rollback notice (jpno::notice_text), else of the re-psn rendezvous notice (waiting / why the games did not meet),
// for jsp_port_menu.cpp. 1 = there is one, 0 = none (rollback not requested, or it started and the rendezvous is not waiting or failed). Any thread; the code is written before main() or by jsp_net_game_install, before the menu exists.
extern "C" int jsp_net_notice(char* line1, int n1, char* line2, int n2)
{
    const int c = g_refusal.load();
    if (c <= 0 || c >= static_cast<int>(jpno::Refusal::Count)) {   // not refused: the re-psn rendezvous notice, if any (waiting, or why the games did not meet)
        std::string a, b;
        if (!g_rdv.read(a, b)) return 0;
        std::snprintf(line1, (size_t)n1, "%s", a.c_str()); std::snprintf(line2, (size_t)n2, "%s", b.c_str());
        return 1;
    }
    const jpno::Notice t = jpno::notice_text(static_cast<jpno::Refusal>(c), g_refusal_src.load());
    if (!t.any()) return 0;
    std::snprintf(line1, (size_t)n1, "%s", t.line1.c_str()); std::snprintf(line2, (size_t)n2, "%s", t.line2.c_str());
    return 1;
}

// Changes whenever the rendezvous notice text changes (jsp_port_menu.cpp re-reads jsp_net_notice while the top list is up). Any thread.
extern "C" unsigned jsp_net_notice_gen(void) { return g_rdv.gen(); }
// ENHANCEMENT (Discord Rich Presence, jsp_discord.cpp): 1 while an online rollback match is running (not the one-machine bench), with its player count
// and whether this copy hosts. Racy plain reads from the presence thread; a stale value shows for one 2 s update at most.
// ENHANCEMENT (Discord Join): the re-psn room of this game (0 = none) and its server; any thread.
extern "C" unsigned long long jsp_net_presence_room(char* server, int sn)
{
    const uint64_t r = g.presence_room.load();
    if (server && sn > 0) std::snprintf(server, (size_t)sn, "%s", r ? g.presence_srv : "");
    return r;
}
// ENHANCEMENT (4-player online): the player count of the agreed 3-4 player mesh this PC is in (0 = none, or 2 players), for jsp_net_native.cpp's team rule.
// Any thread; racy plain reads (the plan is written once by the pump thread before plan_ready).
extern "C" int jsp_net_mesh_players(void) { return g.plan_ready && g.rrz && g.plan.total_players > 2 ? (int)g.plan.total_players : 0; }
extern "C" int jsp_net_presence(int* players, int* host)
{
    *players = g.started_ms && !g.bench ? (int)g.plan.total_players : 0; *host = g.host ? 1 : 0;
    return *players > 0 ? 1 : 0;
}

// ENHANCEMENT (online menus, room tag, toolkit patch 7943; jsp_online_roomdata.cpp): the build word the room tag carries (the one the rollback
// pairing compares, mods folded in, once jsp_net_game_install ran; else build_id()) and whether native-room rollback is on. Any thread (written once at install).
extern "C" uint32_t jsp_net_build_word(void) { return g_net_build ? g_net_build : build_id(); }
extern "C" int jsp_net_native_rollback(void) { return g_nat.on ? 1 : 0; }
// ENHANCEMENT (test15, Rank Match labels: the online hub's tile, the Discord presence): read-only views of g_rk. jsp_net_ranked_rollback: 1 = ranked rooms
// get rollback (JSP_ROLLBACK_RANKED=1 and the detection acts; written once at install). jsp_net_room_kind: the detected kind of that native room
// (0 unknown or another room, 1 Friendly, 2 Ranked; jrk::RoomKind, also in log-only mode). Any thread: racy plain reads of main-thread state, a stale
// value shows for one update at most.
extern "C" int jsp_net_ranked_rollback(void) { return g_rk.on && g_rk.detect == jrk::Detect::Act ? 1 : 0; }
extern "C" int jsp_net_room_kind(unsigned long long room) { return room && g_rk.rk.room == room ? (int)g_rk.rk.kind : 0; }

#endif  // JSP_ROLLBACK_BUILD
