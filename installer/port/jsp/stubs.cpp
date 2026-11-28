/*
 * J-Stars Victory VS+ -- game-specific hooks. From the ps3recomp v0.18.0 project template (MIT). Registers the
 * game-side HLE overrides after this repository's v0.15 port (jstars/port/stubs.cpp, ps3_load_prx_modules):
 * jsp_jobqueue.cpp (cellSpursJq Port2), jsp_sysutil.cpp (cellSearch / cellMusic callbacks) and jsp_hle.cpp
 * (UCS2toUTF8, cellNetCtlGetState, cellSysutilGetBgmPlaybackStatus2).
 *
 * ps3recomp game project -- game-specific hooks and overrides.
 *
 * main.cpp is the runner and is game-agnostic. This file is where a port puts
 * everything that is not: the PRX loading hook it must answer, overrides for
 * firmware functions the HLE library gets wrong for this title, and patches
 * over recompiled code.
 *
 * It starts out as the empty version of all of that, which is what a game with
 * no lifted PRX and no overrides needs.
 */

#include <cstdio>
#include <cstring>

#include "ps3emu/ps3types.h"
#include "ps3emu/error_codes.h"

/* ---------------------------------------------------------------------------
 * PRX loading
 *
 * main.cpp calls this once, after the lifted function table is registered and
 * vm_base is live, before the game runs. A title that lifts a real system PRX
 * -- libsre, which is cellSpurs and cellSync -- loads its image into guest RAM
 * here and registers its exports. Most ports never need to: the HLE library
 * answers those modules instead.
 * -----------------------------------------------------------------------*/

extern "C" void jsp_register_net_probe(void);             /* default-off diagnostic */
extern "C" void jsp_register_job_queue_overrides(void);   /* jsp_jobqueue.cpp */
extern "C" void jsp_register_sysutil_overrides(void);     /* jsp_sysutil.cpp */
extern "C" void jsp_register_hle_overrides(void);         /* jsp_hle.cpp */
extern "C" void jsp_register_autopilot_overrides(void);   /* jsp_autopilot.cpp (test only) */
extern "C" void jsp_register_game_overrides(void);        /* jsp_game.cpp */
extern "C" void jsp_register_unlock_overrides(void);      /* jsp_unlock.cpp */
extern "C" void jsp_register_roster_overrides(void);      /* jsp_roster.cpp (ENHANCEMENT, only with a roster mod in the mods folder) */
extern "C" void jsp_register_port_menu_overrides(void);   /* jsp_port_menu.cpp (ENHANCEMENT, on by default, JSP_PORT_MENU=0 turns it off) */
extern "C" void jsp_register_native_online(void);         /* jsp_net_native.cpp (test only, JSP_NATIVE_TRACE / AUTO_ONLINE) */
extern "C" void jsp_register_online_menu(void);           /* jsp_online_menu.cpp (ENHANCEMENT, layout B online menus; off unless JSP_ONLINE_MENU_B=1) */
extern "C" void jsp_rollback_register_overrides(void);    /* jsp_rollback.cpp (EXPERIMENTAL rollback netcode, off unless JSP_ROLLBACK=1) */

/* Context handlers registered here precede the runtime's (ppu_hle_init runs after this). */
extern "C" void ps3_load_prx_modules(void)
{
    jsp_register_net_probe();
    jsp_register_job_queue_overrides();
    jsp_register_sysutil_overrides();
    jsp_register_hle_overrides();
    jsp_register_autopilot_overrides();
    jsp_register_game_overrides();
    jsp_register_unlock_overrides();   /* ENHANCEMENT, off unless JSP_UNLOCK_ALL=1 */
    jsp_register_roster_overrides();   /* ENHANCEMENT, does nothing without an applied roster mod; after the unlock cheat (it shares the save-update hook) */
    jsp_register_port_menu_overrides(); /* ENHANCEMENT, on by default, JSP_PORT_MENU=0 turns it off; after jsp_register_game_overrides: it chains behind the pad filters set there */
    jsp_rollback_register_overrides();  /* after the registrations above: the fight tick hash the rollback session reads (JSP_ROLLBACK=1 only) */
    jsp_register_native_online();       /* test only (JSP_NATIVE_TRACE=1 / AUTO_ONLINE): chains behind the icall hook and pad filters set above */
    jsp_register_online_menu();         /* ENHANCEMENT, off unless JSP_ONLINE_MENU_B=1; last: its pad filter sees the raw report and empties it while a page is open */
}

/* ---------------------------------------------------------------------------
 * Example: Override a specific NID
 *
 * The module system resolves function imports by NID.  To replace a default
 * HLE stub with custom logic, register your function at init time.
 * -----------------------------------------------------------------------*/

/*
 * Example: override cellGcmSetFlipMode (NID 0xA53D12AE) to force vsync.
 *
 *   static void my_cellGcmSetFlipMode(u32 mode)
 *   {
 *       printf("[hook] cellGcmSetFlipMode: forcing VSYNC (was %u)\n", mode);
 *       // Force vsync regardless of what the game requested
 *       cellGcmSetFlipMode(CELL_GCM_DISPLAY_VSYNC);
 *   }
 *
 * Then in your init code:
 *
 *   ps3::modules::override_nid(0xA53D12AE,
 *       reinterpret_cast<void*>(my_cellGcmSetFlipMode));
 */

/* ---------------------------------------------------------------------------
 * Example: Hook into module loading
 *
 * You can intercept cellSysmoduleLoadModule to perform custom actions
 * when a particular module is loaded.
 * -----------------------------------------------------------------------*/

/*
 *   static s32 my_loadmodule_hook(u16 id)
 *   {
 *       printf("[hook] Module 0x%04X loaded\n", id);
 *
 *       if (id == CELL_SYSMODULE_AUDIO) {
 *           // Perform custom audio backend initialization
 *           init_my_audio_backend();
 *       }
 *
 *       // Call the original implementation
 *       return cellSysmoduleLoadModule(id);
 *   }
 */

/* ---------------------------------------------------------------------------
 * Game-specific patches
 *
 * Sometimes you need to patch recompiled code at specific addresses.
 * Use the patch system to modify behavior without editing generated code.
 * -----------------------------------------------------------------------*/

/*
 *   // Skip an integrity check at guest address 0x00812FA0
 *   ps3::patches::nop_range(0x00812FA0, 0x00812FB0);
 *
 *   // Replace a function call with a direct return
 *   ps3::patches::force_return(0x009A1000, 0);  // return 0
 */
