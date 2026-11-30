# J-Stars Victory VS+ game project (ps3recomp v0.19.0).
# Starts from the ps3recomp v0.18.0 project template (templates/project/CMakeLists.txt, MIT).
# From jsp-vs-ex jstars/port/CMakeLists.txt (Tsamiuy, MIT), adapted to ps3recomp v0.18.0: the project's
# game files list (jstars_*.cpp, left out for now) and the dxguid link (only if the link needs it).
# Built by the installer (installer/tools/firstrun.py) with PS3RECOMP_DIR = the patched toolkit, RECOMP_DIR = the PPU lift
# and SPU_DIR = the lifted SPU jobs, all made on the player's PC from the player's own EBOOT; nothing of them is in git.
# SPU: the 18 JOBCRT jobs are lifted by installer/tools/lift_jobs.py; PORT_ENABLE_SPU (default ON) compiles and
# registers them from SPU_DIR.
cmake_minimum_required(VERSION 3.20)
project(jsp
    VERSION 0.7.1
    LANGUAGES C CXX
    DESCRIPTION "Recompiled PS3 game project (ps3recomp)"
)

# ---------------------------------------------------------------------------
# Standards
# ---------------------------------------------------------------------------
set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Prefer Ninja if available
if(NOT CMAKE_GENERATOR MATCHES "Ninja" AND NOT DEFINED ENV{CMAKE_GENERATOR})
    message(STATUS "Tip: use -G Ninja for faster builds")
endif()

# ---------------------------------------------------------------------------
# The two directories this project is built from
# ---------------------------------------------------------------------------
# PS3RECOMP_DIR is the toolkit checkout: include/, runtime/, libs/, tools/.
# RECOMP_DIR is where the lifter's output for THIS game lives. They are
# separate on purpose -- a port keeps its generated code in its own tree and
# points at whatever toolkit checkout it is building against:
#
#   cmake -B build -G Ninja \
#         -DPS3RECOMP_DIR=/path/to/ps3recomp \
#         -DRECOMP_DIR=/path/to/my_game/recompiled
#
if(NOT DEFINED PS3RECOMP_DIR)
    # Default: this project is still sitting inside ps3recomp/templates/project/
    get_filename_component(PS3RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../" ABSOLUTE)
endif()
get_filename_component(PS3RECOMP_DIR "${PS3RECOMP_DIR}" ABSOLUTE)

set(RECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/recompiled" CACHE PATH
    "Directory holding the lifter's output: ppu_recomp.h and the lifted sources")
get_filename_component(RECOMP_DIR "${RECOMP_DIR}" ABSOLUTE)

message(STATUS "ps3recomp SDK:   ${PS3RECOMP_DIR}")
message(STATUS "Lifted output:   ${RECOMP_DIR}")

if(NOT EXISTS "${RECOMP_DIR}/ppu_recomp.h")
    message(FATAL_ERROR
        "No ppu_recomp.h in ${RECOMP_DIR}.\n"
        "That header and the lifted sources beside it are what "
        "tools/ppu_lifter.py writes. Run the lifter, drop its output there, "
        "or point -DRECOMP_DIR= at wherever it already is.")
endif()

# The lifted translation units. A game's lift is hundreds of generated files,
# so they are globbed rather than listed; re-run CMake after a fresh lift.
file(GLOB RECOMP_SOURCES CONFIGURE_DEPENDS
    "${RECOMP_DIR}/*.c"
    "${RECOMP_DIR}/*.cpp"
)
if(NOT RECOMP_SOURCES)
    message(FATAL_ERROR
        "${RECOMP_DIR} has a ppu_recomp.h but no .c or .cpp beside it. The "
        "lifted functions and the function table live in those; without them "
        "there is nothing to run.")
endif()
list(LENGTH RECOMP_SOURCES RECOMP_SOURCE_COUNT)
message(STATUS "Lifted sources:  ${RECOMP_SOURCE_COUNT} file(s)")

# Entry hooks are a property of the actual generated functions and input image,
# never a manually enabled compile definition. Verify now and before every build
# so a changed/partial lift cannot retain a previous configure's capability.
find_package(Python3 COMPONENTS Interpreter REQUIRED)
set(JSP_LOD_VERIFY_ARGS
    "${CMAKE_CURRENT_SOURCE_DIR}/lod_hooks.py"
    --out "${RECOMP_DIR}"
    --manifest "${CMAKE_CURRENT_SOURCE_DIR}/lift_lod_hooks.json"
    --lifter "${PS3RECOMP_DIR}/tools/ppu_lifter.py"
    --header "${CMAKE_CURRENT_BINARY_DIR}/jsp_lod_hooks_build.h")
if(JSP_EBOOT)
    list(APPEND JSP_LOD_VERIFY_ARGS --image "${JSP_EBOOT}" --region "${JSP_GAME_REGION}")
endif()
execute_process(COMMAND "${Python3_EXECUTABLE}" ${JSP_LOD_VERIFY_ARGS}
                RESULT_VARIABLE JSP_LOD_VERIFY_RESULT)
if(NOT JSP_LOD_VERIFY_RESULT EQUAL 0)
    message(FATAL_ERROR "LOD entry-hook output verification failed; rerun lift")
endif()
add_custom_target(jsp_verify_lod_hooks
    COMMAND "${Python3_EXECUTABLE}" ${JSP_LOD_VERIFY_ARGS}
    COMMENT "Verifying LOD entry hooks against their input program and lift")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/lod_hooks.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/lift_lod_hooks.json")

# ---------------------------------------------------------------------------
# ps3recomp runtime library
# ---------------------------------------------------------------------------
# Built from source as a subdirectory rather than imported as a prebuilt
# archive. A static library carries none of its own link requirements, so an
# imported one arrives without SDL2, pthreads, the Metal frameworks or the
# Winsock/XInput imports -- the link then fails on every platform for a
# different reason. add_subdirectory hands all of that over with the target.
#
# From jsp-vs-ex jstars/port/CMakeLists.txt (JSTARS_AVX2): JSP_AVX2 (default ON) builds for AVX2+FMA CPUs
# (Intel Haswell 2013+, AMD Excavator/Zen) on x86-64. The SPU float helpers have an AVX2 path (spu_helpers.h) that
# a plain x86-64 build never enables, and fmaf (PPU vmaddfp, SPU fma) becomes one instruction instead of a library
# call. -ffp-contract=off everywhere: with FMA available clang would otherwise fuse a*b+c, and a lifted PPC
# fmuls+fadds pair must stay two roundings. -DJSP_AVX2=OFF builds for any x86-64 as before.
option(JSP_AVX2 "Build for AVX2+FMA CPUs (faster SPU/VMX float maths)" ON)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64|X86_64)$" AND CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU" AND NOT MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-ffp-contract=off>)
    if(JSP_AVX2)
        add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-mavx2> $<$<COMPILE_LANGUAGE:C,CXX>:-mfma>)
    endif()
endif()
add_subdirectory("${PS3RECOMP_DIR}" "${CMAKE_BINARY_DIR}/ps3recomp_sdk"
                 EXCLUDE_FROM_ALL)

# ---------------------------------------------------------------------------
# The HLE NID table
# ---------------------------------------------------------------------------
# Maps each firmware import NID onto the handler in the runtime that answers
# it. A port may keep a hand-curated one beside its lift; otherwise generate
# the canonical every-module table, which is what the toolkit's own boot
# harness uses.
if(EXISTS "${RECOMP_DIR}/ppu_hle_nids.cpp")
    set(HLE_NID_TABLE "${RECOMP_DIR}/ppu_hle_nids.cpp")
    message(STATUS "HLE NID table:   ${HLE_NID_TABLE}")
else()
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    set(HLE_NID_TABLE "${CMAKE_CURRENT_BINARY_DIR}/ppu_hle_nids.cpp")
    # The generator discovers handlers from library definitions. Rebuild when
    # an existing module changes, and reconfigure when a new module is added.
    file(GLOB_RECURSE HLE_NID_SOURCES CONFIGURE_DEPENDS
        "${PS3RECOMP_DIR}/libs/*.c")
    # A removed input cannot make the output older than a remaining dependency.
    # Track the list itself so deletions also remove stale handler references.
    set(HLE_NID_SOURCE_LIST "${CMAKE_CURRENT_BINARY_DIR}/hle_nid_sources.txt")
    file(GENERATE OUTPUT "${HLE_NID_SOURCE_LIST}" CONTENT "${HLE_NID_SOURCES}\n")
    add_custom_command(
        OUTPUT "${HLE_NID_TABLE}"
        COMMAND "${Python3_EXECUTABLE}"
                "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
                --out "${HLE_NID_TABLE}" --all
        DEPENDS "${PS3RECOMP_DIR}/tools/gen_hle_nids.py"
                "${PS3RECOMP_DIR}/tools/nid_database.py"
                ${HLE_NID_SOURCES} "${HLE_NID_SOURCE_LIST}"
        COMMENT "Generating the HLE NID -> handler table")
    message(STATUS "HLE NID table:   generated (every module)")
endif()

# ---------------------------------------------------------------------------
# The game executable
# ---------------------------------------------------------------------------
# The PPU boot scaffold is compiled here rather than taken from the runtime
# library: every one of these files #includes the lifter's per-game
# ppu_recomp.h, so they can only be built against a particular lift.
set(PS3RECOMP_SCAFFOLD
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_loader.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_hle.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_fs.cpp"
    "${PS3RECOMP_DIR}/runtime/ppu/ppu_sysprx.cpp"
)

# ---------------------------------------------------------------------------
# Lifted SPU images (optional)
# ---------------------------------------------------------------------------
# A title that runs SPU work gets its images lifted into <SPU_DIR>/<image>/ by
# tools/spu_lifter.py, with a registration TU generated by
# tools/build_spu_workloads.py. cellSpurs dispatches them by content
# fingerprint, so the generated table is keyed to the images THIS build ships:
# a table generated from another release registers signatures that can never
# match, which is worse than shipping none. Both the table and the job-module
# registry self-register from constructors and are therefore optional -- a tree
# that has not lifted its SPU images yet configures and links without them.
set(SPU_DIR "${CMAKE_CURRENT_SOURCE_DIR}/spu" CACHE PATH
    "Directory holding the lifted SPU images (<SPU_DIR>/<image>/spu_recomp.c)")
option(PORT_ENABLE_SPU "Compile and register the title's lifted SPU images" ON)

set(PORT_SPU_INPUTS "" CACHE STRING
    "Input files to scan for all embedded SPU ELF programs (semicolon-separated decrypted ELF/PRX/data paths)")
set(SPU_SOURCES "")
if(PORT_ENABLE_SPU AND PORT_SPU_INPUTS)
    include("${PS3RECOMP_DIR}/cmake/PS3RecompSPU.cmake")
    ps3recomp_generate_spu("${CMAKE_CURRENT_BINARY_DIR}/generated_spu" ${PORT_SPU_INPUTS})
    list(APPEND SPU_SOURCES ${SPU_GENERATED_SOURCES}
         "${PS3RECOMP_DIR}/runtime/spu/spu_dispatch_mt.c")
elseif(PORT_ENABLE_SPU)
    file(GLOB SPU_LIFTED CONFIGURE_DEPENDS "${SPU_DIR}/*/spu_recomp.c")
    if(SPU_LIFTED)
        list(LENGTH SPU_LIFTED SPU_IMAGE_COUNT)
        message(STATUS "Lifted SPU:      ${SPU_IMAGE_COUNT} image(s)")
        # The musttail indirect-branch fast path. Excluded from the runtime
        # library on purpose (see the SDK root CMakeLists): it must be built
        # here, by clang, or the tail call degrades to a plain call and a guest
        # loop that branches indirectly walks the thread stack off its guard
        # page a few thousand iterations in.
        list(APPEND SPU_SOURCES ${SPU_LIFTED}
             "${PS3RECOMP_DIR}/runtime/spu/spu_dispatch_mt.c")
        # Generated beside the lift; each is present only once its generator
        # has been run, so each is included only if it is actually here.
        foreach(gen IN ITEMS spu_workloads.c jobmods_register.c taskset_policy_bytes.c)
            if(EXISTS "${SPU_DIR}/${gen}")
                list(APPEND SPU_SOURCES "${SPU_DIR}/${gen}")
            else()
                message(STATUS "  (no ${gen} -- not registered)")
            endif()
        endforeach()
    else()
        message(STATUS "Lifted SPU:      none found in ${SPU_DIR}")
    endif()
endif()

add_executable(${PROJECT_NAME}
    main.cpp
    stubs.cpp
    jsp_jobqueue.cpp   # cellSpursJq Port2 (after the v0.15 stubs.cpp)
    jsp_sysutil.cpp    # cellSearch / cellMusic callbacks (after the v0.15 jstars_sysutil.cpp)
    jsp_hle.cpp        # UCS2toUTF8, NetCtl GetState, BGM status (after the v0.15 stubs.cpp)
    jsp_autopilot.cpp  # test auto-pilot (AUTO_FIGHT / AUTO_MENU), off unless set
    jsp_game.cpp       # the v0.15 jstars_game.cpp: PC text, Exit Game, menus, HUD size, FPS counter, Training
    jsp_net_probe.cpp  # experimental default-off socket-call discovery
    jsp_net_native.cpp # test only: trace of the game's own online (JSP_NATIVE_TRACE=1) and its auto-pilot (AUTO_ONLINE=host|join)
    jsp_online.cpp     # ENHANCEMENT: reads repsn.ini / community.ini at startup, sets the runtime's online environment
    jsp_unlock.cpp     # ENHANCEMENT: unlock-everything cheat, JSP_UNLOCK_ALL=1 (the launcher's Cheats tab)
    jsp_port_menu.cpp  # ENHANCEMENT: in-game Port Settings page, on by default, JSP_PORT_MENU=0 turns it off (needs toolkit patches 2516-2518 and 6501; US build only)
    jsp_settings.cpp   # ENHANCEMENT: settings file, live values for the in-game settings pages (jsp_settings.h)
    jsp_session_startup.cpp # ENHANCEMENT: actual startup state; no session/ACK activation
    jsp_lod_lifetime.cpp # verified emitted entries + actual loader-buffer identity
    jsp_roster.cpp # ENHANCEMENT: roster section of mod.json (added fighters on the character select), only with a roster mod
    jsp_discord.cpp    # ENHANCEMENT: Discord Rich Presence and Join/Invite over the local Discord app's IPC pipe (JSP_DISCORD=0 off)
    jsp_online_menu.cpp # ENHANCEMENT: the layout B online menus (hub, Rooms, Online Settings) over the game's own art, off unless JSP_ONLINE_MENU_B=1
    jsp_online_roomdata.cpp # ENHANCEMENT: the room tag of this game's rooms and the Rooms page's room list over toolkit patch 7943 (JSP_ROOM_ADVERT=0 / JSP_ROOM_LIST=0 off)
    jsp_hdtex.cpp      # ENHANCEMENT: the disc-locked HD texture pack (HD_TEXTURES=0 off; toolkit 7996 g_hdtex_provider)
    jsp_mods.cpp       # ENHANCEMENT: the mods folder (mods.txt, JSP_MODS_LIST/JSP_MODS_DIR, JSP_MODS=0 off): virtual CPK archives through toolkit patch 6502
    feat_menu_pages.cpp  # ENHANCEMENT: two-page main menu, on by default (MENU_PAGES=0 off); Battle Modes page with Training Mode and Impossible Mode rows
    feat_training_opts.cpp  # ENHANCEMENT: more Training options (CPU Level / Behavior, position resets and saved positions, Support cooldown, Infinite Victory Burst, key line); TRAIN_OPTS=0 off
    feat_training_menu.cpp  # ENHANCEMENT: the two-window Training pause menu (TRAIN_MENU=0: the old Training settings row)
    feat_arcade_coop.cpp  # ENHANCEMENT: Arcade for 2 Players (1 Player / 2 Players window; Player 2 plays the partner in split screen); ARC_COOP=0 off
    feat_model_preview.cpp  # ENHANCEMENT: the Model Viewer in place of the grid on the 1 Player Character Select (Gallery's viewer); MODEL_PREVIEW=0 off
    feat_3v3.cpp  # ENHANCEMENT: 3v3 Free Battle, on by default with the two-page menu (SIX=0 or MENU_PAGES=0 off); the team size window, 3v3 Character Select, six fighters in the fight
    jsp_ghost_rec.cpp  # ENHANCEMENT: the ghost CPU recorder (Phase 0), off by default (JSP_GHOST_RECORD=1): offline fights to run/ghost_rec/*.csv, read only
    jsp_ghost.cpp      # ENHANCEMENT: the ghost CPU driver (Phase 1), off by default (JSP_GHOST_PLAY=<file.jghost>): a ghost plays a CPU slot in offline fights
    jsp_ghost_build.cpp # ENHANCEMENT: ghost creative control, the in-game ghost builder (a C++ port of ghost_build.py, byte-identical; worker thread, only from the Training menu's Rebuild row)
    feat_ghost_training.cpp  # ENHANCEMENT: Ghost Training GT0, offline only: the Training menu's Ghost category, the COM-row Ghost, a ghost match = a standard match
    # ENHANCEMENT, EXPERIMENTAL rollback netcode: every file below does nothing unless JSP_ROLLBACK=1 (docs/ROLLBACK.md)
    jsp_rollback.cpp   # the entry points main.cpp and stubs.cpp call; each returns at once without JSP_ROLLBACK=1
    jsp_sound_preload.cpp # FIX: the sound archive held in RAM in a rollback session (jsp_net_game_install; JSP_SOUND_PRELOAD_MB, 0 off)
    jsp_net_game.cpp   # the game glue: settings handshake, session start, frame hooks, overlays
    jsp_net_session.cpp # UDP transport, rendezvous, GekkoNet session (no game dependency)
    jsp_stepper.cpp    # replay clock and canonical pad record (toolkit patch 7915)
    jsp_snapshot.cpp   # the write-watched snapshot ring the session saves to and rolls back with (toolkit patches 7910-7917)
    jsp_thread_registry.cpp # thread table for the snapshot's freeze (TLS callback in every build; it registers threads only with JSP_ROLLBACK=1 or JSP_SNAPSHOT_THREADS=registry)
    jsp_fight_hash.cpp # fight tick counter and per-tick state hash (the session's tick number and checksum)
    jsp_net_native_fight.cpp # the rollback takes over the game's own online fight (pad take, share pad, net errors); pass-through until armed
    ${PS3RECOMP_SCAFFOLD}
    ${HLE_NID_TABLE}
    ${RECOMP_SOURCES}
    ${SPU_SOURCES}
)

# This explicit canonical player target has no render60 implementation. It is a
# build capability, not an environment default. Replace this witness before
# adding that implementation; unknown configurations must not claim "off".
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/jsp_render60.cpp")
    message(FATAL_ERROR "Update session startup capability before adding render60")
endif()
target_compile_definitions(${PROJECT_NAME} PRIVATE JSP_SESSION_RENDER60_ABSENT=1)
add_dependencies(${PROJECT_NAME} jsp_verify_lod_hooks)

# EXPERIMENTAL rollback netcode (off unless JSP_ROLLBACK=1 at run time): GekkoNet, a pinned copy in gekkonet/ with three marked local additions (BSD-2-Clause,
# gekkonet/PIN.md), built as its own static library so its private headers (net.h, event.h, sync.h, ...) never shadow the toolkit's. Built
# without asio: jsp_net_session.cpp has its own UDP transport (ws2_32 is linked below with the runtime's imports).
file(GLOB GEKKONET_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gekkonet/src/*.cpp")
add_library(jsp_gekkonet STATIC ${GEKKONET_SOURCES})
target_include_directories(jsp_gekkonet
    PUBLIC  "${CMAKE_CURRENT_SOURCE_DIR}/gekkonet/include"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/gekkonet/include/private" "${CMAKE_CURRENT_SOURCE_DIR}/gekkonet/thirdparty")
target_compile_definitions(jsp_gekkonet PUBLIC GEKKONET_STATIC GEKKONET_NO_ASIO)
if(NOT MSVC)
    target_compile_options(jsp_gekkonet PRIVATE -w)   # third-party code (three marked local additions, gekkonet/PIN.md): its warnings are upstream's
endif()
target_link_libraries(${PROJECT_NAME} PRIVATE jsp_gekkonet)
target_compile_definitions(${PROJECT_NAME} PRIVATE JSP_ROLLBACK_BUILD=1)
# FIX (rematch black screen): test-only debug knobs (JSP_SHAREPAD_SKIP_PUSH) are compiled in only with -DJSP_TEST_KNOBS=ON; never in a release or tester build.
option(JSP_TEST_KNOBS "Compile the test-only debug knobs (JSP_SHAREPAD_SKIP_PUSH); never for a release" OFF)
if(JSP_TEST_KNOBS)
    message(WARNING "JSP_TEST_KNOBS=ON: test-only debug knobs are compiled in; do not ship this build")
    set_property(SOURCE jsp_net_native_fight.cpp APPEND PROPERTY COMPILE_DEFINITIONS JSP_TEST_KNOBS=1)
endif()
# The disc the lift is from (firstrun.py: -DJSP_GAME_REGION=US or EU). jsp_region.h: an EU build compiles the US-only features out.
# Unset (a hand-made build without firstrun.py) builds the US code, as before.
if(JSP_GAME_REGION STREQUAL "EU")
    target_compile_definitions(${PROJECT_NAME} PRIVATE JSP_REGION_EU=1)
    message(STATUS "Game region:     EU (the US-only features are compiled out, jsp_region.h)")
else()
    message(STATUS "Game region:     US")
endif()
# The rollback build id from the release content (jsp_build_id.cmake), on the one file that reads it.
include("${CMAKE_CURRENT_SOURCE_DIR}/jsp_build_id.cmake")
jsp_build_id(JSP_NET_BUILD_ID "${PROJECT_VERSION}" "${JSP_GAME_REGION}" "${CMAKE_CURRENT_SOURCE_DIR}" "${PS3RECOMP_DIR}")
# Toolkit patch 2069: the pipelines.bin stamp from the content of the translators and the D3D12 backend (jsp_psow_stamp), on the one
# toolkit file that reads it. The backend is a source of the toolkit's runtime library, so the property is set in its directory.
jsp_psow_stamp(JSP_PSOW_STAMP "${PS3RECOMP_DIR}")
set_property(SOURCE "${PS3RECOMP_DIR}/libs/video/rsx_d3d12_backend.c" TARGET_DIRECTORY ps3recomp_runtime
             APPEND PROPERTY COMPILE_DEFINITIONS PSOW_BUILD_STAMP=${JSP_PSOW_STAMP})
message(STATUS "Rollback build id: ${JSP_NET_BUILD_ID}")
set_property(SOURCE jsp_net_game.cpp APPEND PROPERTY COMPILE_DEFINITIONS JSP_NET_BUILD_ID=${JSP_NET_BUILD_ID})

# The lifted SPU sources use bare #include "spu_context.h". Scope that include
# directory (and their flags) to those TUs alone: adding it to the whole target
# changes the compile command of every lifted PPU TU, and those are large enough
# that the needless rebuild is measured in tens of minutes.
#   SPU_USE_DISPATCH_MT -- route SPU_IB_DISPATCH through the musttail path.
#   -O2                 -- the target-wide -O1 exists for the huge PPU TUs; the
#                          SPU sources are small and decode-hot, so they get
#                          full optimization. The last -O on the line wins.
if(SPU_SOURCES)
    set_source_files_properties(${SPU_SOURCES} PROPERTIES
        INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/runtime/spu"
        COMPILE_DEFINITIONS SPU_USE_DISPATCH_MT)
    if(NOT MSVC OR CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set_source_files_properties(${SPU_SOURCES} PROPERTIES COMPILE_OPTIONS "-O2")
    endif()
endif()

# app.rc carries the icon, the version block and the manifest, and needs a
# resource compiler. Listing it as a source on a host that has none is not a
# link error, it is a "no rule to make" for a file nothing can consume.
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/app.rc")
    target_sources(${PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/app.rc")
endif()

set_source_files_properties(jsp_net_probe.cpp PROPERTIES
    INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/libs/network")
set_source_files_properties(jsp_stepper.cpp PROPERTIES
    INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/libs/input")

target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}"              # verified LOD capability header
    "${RECOMP_DIR}"                            # the generated ppu_recomp.h
    "${PS3RECOMP_DIR}/include"
    "${PS3RECOMP_DIR}/runtime/ppu"
    "${PS3RECOMP_DIR}/runtime/spu"
    "${PS3RECOMP_DIR}/runtime/memory"
    "${PS3RECOMP_DIR}/runtime/syscalls"
    "${PS3RECOMP_DIR}/runtime/platform"        # win32_compat.h and friends
    "${PS3RECOMP_DIR}/libs/video"
    "${PS3RECOMP_DIR}/libs/network/psnr"      # psnr.h (the re-psn client, toolkit patch 7918) for the rollback-over-re-psn transport (jsp_net_repsn_client.h)
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    ps3recomp_runtime
)

# The runtime is C++, and on Apple also Objective-C. Letting CMake infer the
# link language from the generated C would leave the C++ standard library out.
set_target_properties(${PROJECT_NAME} PROPERTIES LINKER_LANGUAGE CXX)

# Windows system import libraries. dbghelp symbolizes crash-handler addresses
# against the PDB, user32 and gdi32 are what the backend's window and its GDI
# present are made of, and winmm is timeBeginPeriod. None of the four names
# anything a POSIX linker can find; the D3D12 backend's own imports come in
# through the #pragma comment(lib) in libs/video/rsx_d3d12_backend.c.
if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE
        dbghelp
        user32
        gdi32
        winmm
    )
    # MinGW ignores #pragma comment(lib), so the backend's imports (and the rest of the runtime's) are named here;
    # same list as the other ports built on the toolkit.
    if(NOT MSVC)
        target_link_libraries(${PROJECT_NAME} PRIVATE
            d3d12 dxgi d3dcompiler dxguid ole32 ws2_32 bcrypt
            shlwapi synchronization psapi
        )
    endif()
endif()

# ---------------------------------------------------------------------------
# Compiler-specific flags
# ---------------------------------------------------------------------------
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(${PROJECT_NAME} PRIVATE
        -Wall -Wextra -Wno-unused-parameter
        -fno-strict-aliasing
        # The lift spells PPC arithmetic as signed C arithmetic, which must wrap;
        # without this, clang exploits overflow UB (e.g. folds "x*x < 0" to false).
        -fwrapv
        # The target-wide -O1 the SPU note above relies on, for a build whose
        # configuration sets no optimisation level (no CMAKE_BUILD_TYPE, or one
        # CMake has no defaults for). Without it every lifted PPU TU compiled at
        # -O0: each static inline helper (ppc_rlw64, vmx_w, vm_read32_inl) is a
        # real call that spills to the stack, and those calls were most of the
        # PPU thread's profile. -O1 keeps the huge TUs' build time sane. Debug
        # and the optimised configurations keep their own levels.
        $<$<NOT:$<CONFIG:Debug,Release,RelWithDebInfo,MinSizeRel>>:-O1>
    )
elseif(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE
        /W3 /wd4100 /wd4244 /wd4267
        /Zc:__cplusplus         # report correct __cplusplus value
        # ppu_recomp.h defines PPU_FENCE, the lowering of the guest's
        # sync/lwsync/eieio/isync, and in C that is <stdatomic.h>. The lifter
        # writes C++ by default, but --single-file writes ppu_recomp.c, and a
        # port that took it would not compile without this. The runtime's own
        # build already carries the same flag for the same reason.
        /experimental:c11atomics
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        _CRT_SECURE_NO_WARNINGS
    )
endif()

# The lifted translation units are machine-generated and can run to hundreds of
# thousands of lines each, so they get their own flags:
#
#   - warnings off. They are about generated code and nobody will act on them,
#     and at this volume they bury the diagnostics that matter.
#   - no floating-point contraction. arm64 fuses a multiply and an add by
#     default; a PPC fmadd is spelt as one where the lifter means one.
#   - /bigobj on MSVC. A single lifted file routinely passes the 65,536-section
#     limit of the default object format.
if(MSVC)
    set_source_files_properties(${RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "/w;/bigobj")
else()
    set_source_files_properties(${RECOMP_SOURCES} PROPERTIES
        COMPILE_OPTIONS "-w;-ffp-contract=off")
endif()

# ---------------------------------------------------------------------------
# Install
# ---------------------------------------------------------------------------
install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION bin)

# ---------------------------------------------------------------------------
# The window launcher (macOS)
# ---------------------------------------------------------------------------
# A title that replaces its executable (sys_game_process_exitspawn, done by a
# port as an exec) loses its window with the old process image. The launcher
# holds the window for the whole session instead: it runs the port with
# PS3RECOMP_HOST_SURFACES set, the Metal backend renders into IOSurfaces it
# shares (libs/video/rsx_host_surface.h), and the image an exec brings up
# attaches to the same window again. One Objective-C file and no runtime
# library, so it builds in seconds:
#
#   ./MyGameRecomp_window [--title T] [--size WxH] -- ./MyGameRecomp <args>
if(APPLE)
    enable_language(OBJC)
    add_executable(${PROJECT_NAME}_window "${PS3RECOMP_DIR}/tools/host_window/host_window.m")
    target_include_directories(${PROJECT_NAME}_window PRIVATE "${PS3RECOMP_DIR}/libs/video")
    target_compile_definitions(${PROJECT_NAME}_window PRIVATE HOST_WINDOW_TITLE="${PROJECT_NAME}")
    target_compile_options(${PROJECT_NAME}_window PRIVATE -fobjc-arc -Wall -Wextra -Wno-unused-parameter)
    target_link_libraries(${PROJECT_NAME}_window PRIVATE
        "-framework AppKit" "-framework Metal" "-framework QuartzCore" "-framework IOSurface")
    install(TARGETS ${PROJECT_NAME}_window RUNTIME DESTINATION bin)
endif()
