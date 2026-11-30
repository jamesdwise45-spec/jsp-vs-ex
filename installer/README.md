# Windows installer

A per-user installer (no admin rights) for the port, and a portable zip made from the same files. They ship none of the
game and download nothing: setup asks for the folder of your own game disc, your own decrypted `EBOOT.elf` (from your own
copy, see RPCS3 and its documentation), copies the port's sources, a
pinned compiler and a Python to the install folder, and then builds the port there (`installer/tools/firstrun.py`: lift,
SPU jobs, compile). You need no Visual Studio: the compiler (llvm-mingw, with CMake and Ninja) is in the package. The
installer and the program contact no server: no update check, no crash report, no telemetry. The one exception is
Online Battle (experimental), which is off until the player chooses a server in the settings window's Online tab (the game talks to that
server only for Online Battle), and Discord Rich Presence, which is off until a Discord application is set (`JSP_DISCORD_APP_ID`). See
[Online Battle](#online-battle-experimental).

**The compile step has not been run on a real Windows PC.** See the table.

## Status

| Setup | What | State | Tested on |
|---|---|---|---|
| Windows 10/11, native | Inno Setup wizard, build step with the bundled llvm-mingw, launcher, portable zip | implemented, not run on Windows | - |
| Windows 10/11, native | The earlier version of this installer, which needed Visual Studio 2022 Build Tools (replaced by this change) | tried by the maintainer, reported in issue #5 | see the issue |
| Linux, Windows exe under Wine/Proton | Wizard pages, silent install and uninstall, the lift and SPU steps with the bundled Windows Python, the compile with the bundled Windows llvm-mingw (CPU only, no game started) | verified, one run each: silent install and uninstall, the lift and SPU steps, the compile (no game started). Not run: the wizard walk with the Portable box ticked | Proton-GE (Wine reports 2 CPUs), US disc and its decrypted `EBOOT.elf` |
| Any host with Python 3 | `firstrun_selftest.py`, `portable_selftest.py` (everything up to the compile) | verified | Linux, real US disc folder and `EBOOT.elf` |
| Windows 10/11, native | The launcher's disc check and CPU boost; whether the boost changes the sound problem seen in #5 | implemented, untested (compiled on Linux only) | - |

"Verified" means a run on that setup; "implemented" means the code is in but was not run there.

## What is here

| Path | What |
|---|---|
| `installer/jsp.iss` | The Inno Setup 6 script: disc and EBOOT checks, RPCS3 page, Portable task, install, build step, uninstall; it compiles the settings window (`launcher/JStarsLauncher.cs` as `jsp-settings.exe`, with the C# compiler that comes with Windows) that the shortcuts open |
| `installer/launcher/launcher.c` | `jsp-launcher.exe`, a small program the installer's shortcuts start. It checks that the disc folder exists (message box if not), reads `paths.txt` and `play_settings.txt`, leaves the power plan alone (`CPU_BOOST=1` sets its maximum processor state to 100 % while the game runs and puts the old values back afterwards) and starts the built game. It does not replace `launcher/JStarsLauncher.cs` |
| `installer/tools/assemble_payload.py` | Collects what setup copies: the port (`installer/port`, today ps3recomp v0.19.0; `--tree current` is the default and the only tree built, `v18`/`v19` are other names for it; `--tree legacy`/`v15` exit with a pointer to the git tag `legacy-v15`, see issue #152), the patched toolkit (`export_toolkit.py`), the toolchain, the Windows Python, `firstrun.py`, licences, and `tree.txt` naming the tree |
| `installer/tools/firstrun.py` | The build step that runs on the player's PC after setup copied the files. Preflight checks with named codes, then resumable steps whose markers hold an input fingerprint; a new log per run in `logs\firstrun-<time>.log` (the newest five are kept) |
| `installer/tools/lift_jobs.py` | The same for the v0.19.0 tools (the current tree): scan, wrap, lift, `spu_workloads.c` |
| `installer/tools/export_toolkit.py` | Exports the pinned ps3recomp v0.19.0 commit with `git archive` and applies `installer/port/patches/*.patch` |
| `installer/port/jsp/`, `installer/port/patches/` | The current port: the game glue (`CMakeLists.txt`, `main.cpp`, `stubs.cpp`, `jsp_*.cpp`) and the toolkit patches. Nothing from the game is in them; the PPU and SPU lift are made on the player's PC from the player's EBOOT |
| `installer/port/test/` | Scripted pad routes for testing the installed current-tree game without a controller (see "Test routes" below) |
| `installer/tools/installer_art.py` | Draws the wizard images and icons at build time in the site's menu look, with the helpers of `tools/site/repo_art.py` and the palette `data/theme.json` (needs Pillow, no font file); nothing generated is committed |
| `installer/tools/ex_logo_art.py` | Draws `ex_logo_A.rgba`, the "EX" that toolkit patch 2013 puts in place of the "+" in the title logo, from polygons (our own art, needs Pillow and numpy); `assemble_payload.py` runs it and `firstrun.py` places the file next to `jsp.exe`. `JSP_EX_LOGO=0` in the settings file keeps the "+" |
| `installer/tools/installer_music.py`, `installer/music/` | Renders the six opt-in music tracks (formulas, credits and sources in `tracks.tsv`) to WAV files at build time with plain Python; the wizard's "Enable Music?" box (bottom left, off by default, silent installs never play) loops one at random. Credits and licence in `NOTICE.md` |
| `installer/tools/rpcs3_locate.py`, `installer/tools/test_rpcs3_locate.py` | A shared, read-only helper that finds the folders, game, update, fonts, saves and decrypted `EBOOT.elf` of an RPCS3 install, vendored unchanged (see `NOTICE.md`), with its own test |
| `installer/tools/rpcs3_wizard.py`, `installer/tools/rpcs3_wizard_test.py` | The wizard's side of it: the page "Use your RPCS3 install?" pre-fills the disc folder, the dev_flash folder and an already decrypted `EBOOT.elf`, and offers the save import (see below). The test uses fake RPCS3 trees |
| `installer/tools/support_bundle.py`, `support_bundle_test.py` | The Start-menu entry "Make a support bundle" (`support-bundle.cmd` in the payload, also in the portable zip) runs it with the bundled Python: one `jsp-support-<version>-<time>.zip` of the logs and settings on the Desktop. Host test: `python3 -I installer/tools/support_bundle_test.py` (a synthetic install folder, no game data) |
| `installer/tools/firstrun_selftest.py` | Checks `firstrun.py` up to the compile against a real disc folder and EBOOT.elf; `--units` needs no game data (fingerprints, path refusals, moved folder, log rotation) |
| `installer/tools/present_pass_test.py`, `present_pass_test.c` | Windows (D3D11 WARP, d3dcompiler; CI's llvm-mingw): the present pass of toolkit 8001/8003/8004/8005/8007, its shader text taken from the patched backend. All 34 macro combinations compile; the downsample filter, neutral GRADE / LIGHT, LIGHT and HDR10 (PQ) against CPU references. |
| `installer/tools/steam_shortcut.py`, `steam_shortcut_test.py` | The unchecked "Add to Steam" box on the last page: appends a non-Steam shortcut to each Steam account's `shortcuts.vdf` (stdlib Python, refuses while Steam runs or when the file does not parse, backup first, idempotent). Test on fixture files: `python3 -I installer/tools/steam_shortcut_test.py` |
| `installer/tools/quote_arg_test.py` | Plain Python, no Windows: a model of the Windows argv rules checks that `ArgQ` in `jsp.iss` (used for every path in `build-again.cmd` and the RPCS3 helper calls) round-trips paths that end in a backslash or a drive root, and that the old `"PATH"` form does not. |
| `installer/tools/unlock_option_test.py` | Plain Python, no Windows: source checks that the opt-in "Unlock everything" option of the v19 launcher backs the save up before the start, never starts after a failed backup, unticks after one use, never writes the switch to the settings file, and that the port registers its hook only when `JSP_UNLOCK_ALL` is set; also the installer's unchecked "Unlock everything" task with its test/normal save choice, the `jsp-install.ini` keys `unlock` and `savemode`, and the launcher's separate test save (`PS3_GAMEDATA_ROOT=<hdd0>_gamedata_test`, set only for it). See [UNLOCK_ALL.md](../docs/notes/UNLOCK_ALL.md). |
| `installer/tools/safemode_test.sh` | Host C++ (g++): `jsp_safemode.h`, the safe mode of an automatic resolution: the step down, the 10-second watch, the settings file edit, and that a choice in Options > Port Settings drops `RES_SCALE_AUTO`. |
| `installer/tools/autores_test.py` | Plain Python (the C# cross-check needs Windows' .NET Framework 4 `csc`): the first-launch `RES_SCALE` rule. Both launchers carry the same `AutoRes` block with firstrun.py's numbers and use it only without a `RES_SCALE` line; `firstrun.display_defaults` writes only when the settings file has no `RES_SCALE` line. |
| `installer/tools/preset_test.py` | Plain Python (the C# checks need Windows' .NET Framework 4 `csc`): the launcher's Remaster look preset. Its keys are presentation-only in the session registry, read by a toolkit patch, no diagnostics, no PACE; off by default (firstrun writes none, the window only through the preset); the Stock / On / Custom rule run on a table; the whole launcher compiles. |
| `installer/tools/script_paths_test.py`, `launcher_settings_test.py`, `fake_tool.c` | Run on Windows (or a Windows Python under Wine/Proton) with `fake_tool.c` compiled: which folder names break the generated `build-port.cmd`, and the settings order of the launcher |
| `installer/tools/port_menu_test.sh`, `overlay_font_test.sh`, `port_overlay_test.c`, `menu_label_art.py`, `menu_font_art.py` | The Port Settings page (on by default, `JSP_PORT_MENU=0` turns it off): `bash installer/tools/port_menu_test.sh` is a host test of the page's pad logic and its editable Online page against a fake backend (g++ only; CI runs it). `overlay_font_test.sh` draws the glyph atlas through a model of the overlay's two-pass text blit and checks no letter covers its neighbour (needs Pillow, numpy and the font; not in CI). `port_overlay_test.c` tests the toolkit's overlay (needs the patched toolkit, see its header). The two `_art.py` scripts draw the label and glyph art at payload build time from Fira Sans Heavy Italic (`build/installer/fonts/`; needs Pillow and numpy) |
| `installer/tools/settings_test.sh`, `settings_test.cpp` | Host test (g++ only; CI runs it) of the in-game settings pages: `installer/port/jsp/jsp_settings.h` (key table, settings file model, the launcher's key and button rules), `jsp_settings.cpp` (file, live values), the pages against a fake file, and the key table against `launcher/JStarsLauncher*.cs`, the readers and the defaults. |
| `installer/tools/version_line_test.sh`, `version_line_test.cpp` | Host test (g++ only) of `installer/port/jsp/jsp_version_line.h`: which version the main-menu line shows (`release.txt` of a release build, or the test switch `JSP_PORT_VERSION`), the off switch and the text. `assemble_payload.py --release X.Y.Z` (passed by `release.yml`) writes `release.txt` after checking it equals `installer/VERSION` |
| `installer/tools/assemble_portable.py` | Packs the same payload as `jsp-<version>-portable.zip` with `run.cmd` and a short readme |
| `installer/tools/fetch_toolchain.py`, `toolchain.json` | Downloads llvm-mingw, CMake, Ninja, their licence texts and the FFmpeg source (its libavcodec/libavutil headers only go into the payload, for the opening-movie decoder) on the machine that builds the installer, checks the pinned SHA-256 of each, unpacks them into a cache. Nothing downloaded is committed |
| `installer/tools/stage_repsn_app.py`, `repsn_app_bundle_test.py` | ENHANCEMENT: stages the optional re-psn desktop app (the `re-psn-app` entry of `toolchain.json`, fetched and hash-checked by `fetch_toolchain.py`) to `build/installer/re-psn-app/` for the unticked `repsnapp` task; refuses anything but the release's one folder with its six files, stages five (not the window program) plus a generated `THIRD-PARTY-LICENSES.txt`, and refuses any output inside the payload. The test needs no network. See [Optional: the re-psn desktop app](#optional-the-re-psn-desktop-app) |
| `installer/tools/llvm-mingw.cmake` | CMake toolchain file for the bundled compiler |
| `installer/licenses/LGPL-2.1.txt` | The one licence text kept in the tree (some MinGW-w64 headers are LGPL-2.1+); the others are fetched with pinned hashes |
| `installer/tools/firstrun_selftest.py`, `portable_selftest.py`, `make_fixture.py` | Host checks of `firstrun.py` and the portable path, up to the compile; `make_fixture.py` writes a small fake disc folder (no game data) |

## Test routes

`installer/port/test/` holds two scripted pad routes and `run-route.cmd`, which runs the installed game with one of them:

    installer\port\test\run-route.cmd installer\port\test\fight-route-us.txt "C:\path\to\the\install folder"

The runner puts the route's one event line into `PAD_SCRIPT`, sets `PAD_CLOCK=flips` and starts `jsp-launcher.exe`; the
game's pad library then presses the buttons at the given display flips, so a run reaches the same screen each time
without a controller. Events are `time:mask` or `time:mask:polls` (hold length), comma-separated; the masks are listed in
each file.

- `fight-route-us.txt`: US disc with an existing save. Main Menu, Free Battle, Ichigo + Gintoki + Luffy (support) against
  Goku + Naruto, random stage. The fight is on screen at about flip 28400; SQUARE presses from 28700 attack.
- `fight-route-eu-firstboot.txt`: EU disc on a fresh install (no save). It answers the first-boot save dialog, then
  follows the same route 600 flips later; the fight is on screen at about flip 28500.

A fresh US install shows the same first-boot dialog, which `fight-route-us.txt` does not answer: start the game once and
create the save, or use the EU file's first five events as a prefix (not tried on US).

## Building the installer (Windows)

You need: Git, Python 3 with Pillow and numpy (`python -m pip install pillow numpy`), Inno Setup 6.7 or newer (`ISCC.exe`), internet access
for the toolchain download, the 64-bit embeddable Python package from python.org (3.13 was used), and
`FiraSans-HeavyItalic.ttf` (Fira Sans 4.301 from github.com/bBoxType/FiraSans, SIL OFL 1.1;
the workflow's pinned URL and SHA-256 are `FIRA_*` in `.github/workflows/installer.yml`). No Visual Studio and no separate C compiler: the launcher is compiled with the
downloaded llvm-mingw.

```
git clone --recurse-submodules https://github.com/Tsamiuy/jsp-vs-ex.git
cd jsp-vs-ex
mkdir build\installer\fonts
rem put FiraSans-HeavyItalic.ttf in build\installer\fonts
rem unpack the embeddable Python into build\installer\toolchain-cache\python (python.exe directly inside)
python installer\tools\fetch_toolchain.py
python installer\tools\stage_repsn_app.py
python installer\tools\installer_art.py
python installer\tools\installer_music.py
build\installer\toolchain-cache\trees\llvm-mingw\bin\x86_64-w64-mingw32-clang.exe -O2 -mwindows -s -o build\installer\jsp-launcher.exe installer\launcher\launcher.c
python installer\tools\assemble_payload.py
rem (--tree current is the default, today the v0.19.0 port in installer/port; the earlier v0.15 port is no longer built, see tag legacy-v15; --toolkit-repo and --no-fetch: see the script)
ISCC.exe /DPayload=%CD%\build\installer\payload /DRepsnApp=%CD%\build\installer\re-psn-app /O%CD%\build\installer\out %CD%\installer\jsp.iss
rem (leave out /DRepsnApp, and the stage step, for a setup without the optional re-psn desktop app task)
python installer\tools\assemble_portable.py
```

The results are `build\installer\out\jsp-setup.exe` and `build\installer\out\jsp-<version>-portable.zip` (its SHA-256 is printed; the
workflow's `SHA256SUMS` file covers both). Give `/DPayload` and `/O` as full paths as above: ISCC resolves a relative `/DPayload` from the script's folder and
fails with "Invalid file handle". `fetch_toolchain.py --check --strict` validates the pins without a download.
`<version>` is the text in `installer/VERSION`; change it only with `python3 tools/release.py bump` (see CONTRIBUTING.md, Releases).
The FFmpeg entry is GitHub's zip of the n9.0.1 tag: GitHub does not promise the same bytes forever, so a hash mismatch there
most likely means it was re-packed (check the tag, then refill). Its majors (avcodec 63, avutil 61) must match the RPCS3 DLLs
players have; firstrun.py's check M1 warns when they do not.
The current tree's toolkit is taken from the submodule
`third_party/ps3recomp` (pinned to the v0.19.0 commit): when that checkout is at another commit, `assemble_payload.py` fetches the
`v0.19.0` tag into it once, on the machine that builds the installer; the player's PC needs no network.
`assemble_payload.py` refuses to finish when the payload holds a file kind that the game ships (`.elf`, `.bin`, `.sfo`,
`.psarc`, `.edat`, `.self`, `.sprx`), and `assemble_portable.py` refuses a payload that already holds first-run output.

The `clang.exe` launcher line, `ISCC` on Windows and the finished package are untested on Windows (the launcher source was
compiled with MinGW-w64 GCC on Linux; the wizard and the payload ran under Wine/Proton).

On GitHub: the `installer` workflow (`.github/workflows/installer.yml`, Actions tab, **Run workflow**) runs the same steps on a
Windows runner and keeps `jsp-setup.exe`, the portable zip if asked and `SHA256SUMS` (`sha256sum` format, one line per file) as a workflow artifact for 7 days
(changeable when started), visible to whoever can see the repository. It downloads the embeddable Python and the font itself,
pinned by SHA-256 in the workflow. Started by hand, or by `release.yml`, which builds a release's files with it and creates a draft release; nothing is published until the draft is published by hand.

For an unattended test of the wizard pages without a build:
`jsp-setup.exe /VERYSILENT /DISC=<disc folder> /EBOOT=<EBOOT.elf> /SKIPBUILD=1`. Add
`/TASKS=portable` to keep saves and settings in the install folder (the Portable task). Uninstalling a portable install asks
whether to delete them; a silent uninstall keeps them unless `/REMOVEDATA=1` is given.

The unchecked task "Unlock everything (cheat)" (`/TASKS="unlock,unlock\testsave"` or `"unlock,unlock\normalsave"`) writes `unlock=` and `savemode=` into `jsp-install.ini`
and nothing else: the launcher's Cheats tab then has its box ticked, and "Save in use" set to the separate test save (default) or the normal save. The unlock itself still
happens only at Start Game, after a dated backup, and a normal save is asked about first. The test save is the folder `hdd0_gamedata_test` beside the normal `hdd0_gamedata`;
the installed game data is shared. See [UNLOCK_ALL.md](../docs/notes/UNLOCK_ALL.md). The wizard and the launcher parts are not built or run on Linux; only the source checks run there.

### Optional: the re-psn desktop app

The unchecked task "re-psn desktop app (pre-release): play first, host if it works for you" (`/TASKS=repsnapp`) copies the
[re-psn](https://github.com/undecuple/re-psn) desktop app into `{app}\re-psn-app-v0.9.0-windows-amd64\`: `re-psn-app.exe`,
`re-psn-host.exe`, the app's `LICENSE`, `NOTICE.md` and `README.md`, and `THIRD-PARTY-LICENSES.txt` (the licence texts of the Go modules, added by this project), kept together. The release's `re-psn-window.exe` (the
Rust/Tauri window program) is deliberately left out, because the licence texts of its crates are not in the v0.9.0 archive; the app
opens your web browser instead, and a later pin adds the window back once re-psn ships a generated third-party licence file. The tasks page says,
under the list:

- pre-release, and the app is partial / in progress: play first, host if it works for you;
- it is unsigned, so Windows SmartScreen may warn;
- hosting from it on native Windows is not verified (re-psn tested it only under Wine);
- there is no public server and no accounts: each host is a private server for friends;
- the game connects without the app;
- setup only copies it: nothing is started, nothing is added to [Run] or the Run key, and no firewall rule is added.

How it gets into the setup: `toolchain.json` pins `re-psn-app-v0.9.0-windows-amd64.zip` from the public v0.9.0 release
(`stage_only`, SHA-256 `6849472d54a7c5489625c0bfcf0a3bef63a47b702209dacae52588325aeb50c8`); `fetch_toolchain.py` downloads it at
build time, checks that hash and the release's own `SHA256SUMS` (`sha256_list`), and unpacks it with its usual member checks.
`python installer\tools\stage_repsn_app.py` then copies the one folder to `build\installer\re-psn-app\` only when the cache holds the
manifest's hash and the folder holds exactly the release's six files (anything missing, extra or renamed is refused); it stages five of them, without `re-psn-window.exe`, and refuses an output
inside the payload (and an existing output folder that is not one an earlier stage made: it is never deleted; a refused run removes only an earlier stage's folder, marked by `.jsp-stage-output`), so neither the payload nor the portable zip carries it. ISCC gets `/DRepsnApp=%CD%\build\installer\re-psn-app`;
without it the task does not exist. The zip is never committed, and the player's install downloads nothing. Not in the portable zip.

The tasks page's caveat label takes the task list's width, sizes its height from its own text (`AdjustHeight`) and is anchored
left, right and bottom, so it stays whole and below the list when the wizard (resizable under `WizardStyle=modern`) is resized.

Licences: the release archive carries no licence texts for the Go modules linked into the two Go programs (the only programs shipped), so
`stage_repsn_app.py` adds `THIRD-PARTY-LICENSES.txt` to the staged folder. The table `installer/tools/repsn_app_licenses.json` has, for each of the
17 modules linked into the Windows programs (taken from re-psn's `app/go.mod` and `go.sum` at the v0.9.0 tag and `go list -deps` for windows/amd64; test-only and Unix-only modules left out; the standard library at go1.27.4, which built the release exes), the version, licence, copyright line, the URL
of its licence text at that exact version and the text's SHA-256. The texts are not committed: the stager downloads each into the toolchain cache at build
time (the only download besides `fetch_toolchain.py`'s) and refuses and deletes any whose SHA-256 differs. For a later pin: update the table from that
tag's `go.mod`, fetch each text at its version and set the SHA-256; `repsn_app_bundle_test.py` checks the module list against the expected one.
`NOTICE.md` lists every module, version and copyright line.

The settings window's Online tab then has an "Open the re-psn app" button (installed launcher only; it starts `re-psn-app.exe` with `ui
--browser` and does not wait for it; host test `launcher_repsn_app_test.py`), see
[docs/ONLINE.md](../docs/ONLINE.md#the-re-psn-desktop-app-optional).
Known limit: v0.9.0 does not have the member-ID wrap fix (re-psn #248), which is on re-psn's main and not in a release yet.
Host test: `installer/tools/repsn_app_bundle_test.py` (pin, hash and list checks with fixture zips, the staging rules, and source
checks of `jsp.iss`, the workflow and the licence lines). Not run: ISCC with `/DRepsnApp`, the tasks page on screen (at the default
size and resized), the app itself.

## Support bundle

If a first run fails, the game shows a black screen or setup stops, click **Make a support bundle (JSP Fan Revival)** in the Start menu (portable zip: double-click `support-bundle.cmd`). It makes `jsp-support-<version>-<time>.zip` on the Desktop (in the install folder if there is no Desktop), selects it in Explorer, and sends nothing anywhere: you attach the file to an issue yourself.

In the zip, as text with your user profile folder replaced by `%USERPROFILE%`: the `logs` and `build` step logs, `game\run` logs (`launcher_log.txt`, `play_stdout.txt`, `play_stderr.txt`, `play_stderr.prev.txt` from the launch before, `boost-restore.txt`), `play_settings.txt` (install folder or the settings folder in AppData), `jsp-install.ini`, `build-again.cmd`, `paths.txt`, `VERSION.txt` and `tree.txt` when present, the newest two Inno Setup logs from the temp folder that mention this app, and a `facts.txt` (port version, Windows version, CPU count, RAM, free space on the install drive, Python version, whether `game\jsp.exe` exists with size and date, which first-run steps finished, the GPU name if a log has it, the CPU model, whether it has AVX2, each display adapter's driver version, each display with its monitor name, size and refresh rate, the display the game window is on when the game is running, how the game presents frames (the `[D3D12] present:` line of its start-up log), the netcode (the mode the settings choose: Off, Delay, or Rollback direct or over re-psn, host or join, relay allowed or not; and for each of the last two launches whether rollback started or was refused and why, the path, whether the session synchronized, the rollback and desync counts and the key `[net]` lines, read before the size cap shortens any log), and what was shortened or refused). The re-psn server address, the rollback join address, online names and IP addresses (other than loopback) are replaced by placeholders in every file, and `facts.txt` says only whether they are set. Open the zip and look before you attach it.

Never in the zip: the EBOOT, disc files, saves (`hdd0`, `.sav`), lifted code, shader caches, binaries or an environment dump. Total text is capped at 20 MB; over that, the oldest lines of the largest logs are cut and `facts.txt` says so. Paths outside your profile folder (for example the disc folder on another drive) stay as they are.

## Host checks

`python3 -I installer/tools/firstrun_selftest.py APP_ROOT DISC_FOLDER EBOOT.elf SCRATCH_DIR` and
`python3 -I installer/tools/portable_selftest.py SCRATCH_DIR PAYLOAD_DIR DISC_FOLDER EBOOT.elf` need a payload made by
`assemble_payload.py` (`APP_ROOT` and `PAYLOAD_DIR`), a real disc folder and a decrypted `EBOOT.elf`. They run the build
step up to the SPU lift and stop before the compile; on Linux or macOS they take a few minutes. `make_fixture.py DIR` writes
a fake disc folder and an `EBOOT.elf` stand-in for the checks that need no real data.

## Firewall rule

The **Allow online play through Windows Firewall** task adds one inbound UDP allow rule named `JSP Fan Revival online play` for this
installation's `game\jsp.exe`. Setup (before adding it again) and uninstall remove only a rule with that exact name **and** that program
path; rules the player or Windows made for the program, and the same-named rule of another installation in another folder, are kept.
Uninstall first reads the rules (no administrator rights needed) and asks for them (UAC) only when this installation owns a rule.
Source and model checks: `python3 -I installer/tools/firewall_rule_test.py` (CI runs it).

Manual check on a Windows test PC or VM, never on a PC whose rules matter (an elevated PowerShell; `A` and `B` are two install folders):

    $A = "C:\JSPTest\A\game\jsp.exe"; $B = "C:\JSPTest\B\game\jsp.exe"; $N = "JSP Fan Revival online play"
    netsh advfirewall firewall add rule name="$N" dir=in action=allow protocol=UDP program="$A" enable=yes
    netsh advfirewall firewall add rule name="$N" dir=in action=allow protocol=UDP program="$B" enable=yes
    netsh advfirewall firewall add rule name="my own jsp rule" dir=in action=block protocol=UDP program="$A" enable=yes
    netsh advfirewall firewall delete rule name="$N" program="$A"    # the command setup and uninstall run for A
    Get-NetFirewallApplicationFilter -Program $A, $B | Get-NetFirewallRule | Select-Object DisplayName, Action
    # expected: "my own jsp rule" (Block) for A and "JSP Fan Revival online play" for B; then remove the three test rules

Then install into `A` with the task, uninstall, and check the same listing: B's rule and the custom rule are still there.

## What the player needs

- The disc folder (the one that holds `PS3_GAME`), US BLUS31519 or EU BLES02136. Setup reads it in place.
- The decrypted `EBOOT.elf` of the same copy. No `dev_flash` folder: the game reads nothing from it (tested with an empty
  folder: menus, a fight and sound); `/DEVFLASH=` and `firstrun.py --devflash` still take one, else the install's own empty `dev_flash`.
- Windows 10 or 11, x64. Several GB of free disk space in the install folder and a long first build. The build runs at most
  one compile per CPU core and no more than there are free GB of RAM (an assumption of 1 GB per compile, from a Linux build
  whose largest compiler process used 887 MB).
- The folder must be writable and its path short. The portable zip must not be unpacked under `Program Files`.

If the build stops, `Build again` in the Start menu runs the same command; finished steps are kept.


## Use your RPCS3 install (optional)

The first page after the welcome page asks "Use your RPCS3 install?". If the RPCS3 folder field is filled (it is pre-filled when RPCS3 is in a usual
place) setup looks, read only, at that RPCS3's `games.yml`, `vfs.yml` and its game folders and fills in the disc folder (US BLUS31519 or EU
BLES02136; the game update is not used) and a decrypted `EBOOT.elf` that already sits beside the game. You can change every
field on the next pages, and an empty field means RPCS3 is not used. What it could not find is said in plain words on the page (for example: no
decrypted `EBOOT.elf` beside the game, which you make from your own copy: see RPCS3 and its documentation). Setup never opens `.rap` files,
`act.dat`, RPCS3's cache or its `exdata` folder.

**Read-only disc.** If the disc folder is on a disc drive or a mounted image (Windows reports a CD/DVD-type drive), the decrypted `EBOOT.elf` cannot be created beside the `EBOOT.BIN` there. When the EBOOT field is empty or the file is not found, setup (and the `E1` line of `firstrun.py`) says so: copy `EBOOT.BIN` to a normal folder, make `EBOOT.elf` from that copy (from your own copy, see RPCS3 and its documentation) and select it. Setup asks Windows for the drive type first; for other drives it creates a file with an unused name in `PS3_GAME\USRDIR` and deletes it at once, only on this error path, to see whether the folder can be written.

**Save import.** When RPCS3 has a save of the game (`NPUB31647-B0`), a page before the Ready page lists what importing would do: the files that
would be copied, the ones that would replace a file already in this port's save folder (`REPLACES`), and the ones only in the port's save folder, which stay as
they are. Nothing is copied unless you tick "Import this save", and the copy only runs if the list is still the same when setup copies (otherwise nothing is
written). The destination is the port's save folder (`%APPDATA%\JSP Fan Revival\hdd0`, user `00000001`); nothing is deleted and RPCS3 is never written to.
The save's `PARAM.SFO` can hold your PlayStation account id: it is copied as a file and its content is never read into the log.
Close the game and RPCS3 before importing. The helper stages incoming files before replacing any save file and restores replaced files if
an I/O error interrupts that save's import. If restoration also fails, it keeps the originals in a `.jsp-save-import-*` folder beside the save
and reports `rollback_failed` with that recovery folder; preserve it and restore its `old` files before playing. Linked save destinations are
refused. An interruption or unexpected exception during replacement or restoration also preserves this recovery folder and propagates the
exception. This protects against ordinary I/O errors, but does not make an import immune to power loss or another program changing the save.

For tests: `/RPCS3=<folder>` gives the folder to a silent install, which then fills `/DISC` or `/EBOOT` when you did not give it (a given value wins),
and `/IMPORTSAVE=1` imports the save. The log (`/LOG=`) holds the helper's `--json --redacted` output (lines starting with `rpcs3_wizard>`), never a
real path. Run `python installer/tools/test_rpcs3_locate.py` and `python installer/tools/rpcs3_wizard_test.py` to check the helpers.

## Settings: which file wins

`jsp-launcher.exe` reads `paths.txt` first, then exactly one settings file (`KEY=VALUE` lines, for example `RES_SCALE=3` or `FULLSCREEN=1`).
The first rule that applies wins; files of different rules are never merged. The launcher writes one line naming the rule to
`game\run\launcher_log.txt`, for example `settings: install folder (play_settings.txt)`.

| Rule | Where | Log line starts |
|---|---|---|
| 1. one-run flag | `jsp-launcher.exe --settings <file>` (this start only) | `settings: command line` |
| 2. marker file | an (empty) `settings_here.txt` in the install folder: then only `<install folder>\play_settings.txt` is read, never AppData | `settings: marker file` |
| 3. install folder | `<install folder>\play_settings.txt` | `settings: install folder` |
| 4. AppData | `%APPDATA%\JSP Fan Revival\play_settings.txt` | `settings: AppData` |

With none of them the defaults apply (`settings: none found`). The installed game data (saves) stays where `paths.txt` says.

The mods folder's enable list, `mods.txt`, is looked for next to the settings file that won, or in the install folder when no
settings file was found (a proposal still to be confirmed). The launcher passes its path to the game as `JSP_MODS_LIST`, and the
mods folder `<install folder>\mods`, when it exists, as `JSP_MODS_DIR`; a value already set (in the settings file, say) is kept,
and `JSP_MODS=0` turns mods off. It writes a second line to `launcher_log.txt`: `mods: N listed (<path of mods.txt>)` (a path under AppData is shown as `%APPDATA%\...`), where N counts
the lines that name a mod, `mods: 0 listed (<path>, not found)` without a list, or `mods: off (JSP_MODS=0)`. The game itself reads
and checks the list (its `[mods]` lines in `play_stderr.txt`). Mods are a framework in progress: there is no mod to install yet.

## Online Battle (experimental)

Quick start for players: [docs/ONLINE.md](../docs/ONLINE.md).

The game's own Online Battle can run against a [re-psn](https://github.com/undecuple/re-psn) server instead of PSN: a small
matchmaking server (MIT, a maintained fork of [psnr](https://github.com/sp00nznet/psnr)) that one player, or anyone, hosts. Rooms, search and the player list go through the server; the
match itself goes peer to peer between the players' games, through the server's relay when a direct link fails and the host turned the relay on (`-relay`). It is in
the installer's only tree (`--tree current`, see above); the retired legacy tree (tag `legacy-v15`) never had them.
**Online service:** a fresh install is offline; this repository names no server and no Discord application. A package may ship one
service as `online-service.ini` in the install folder (`assemble_payload.py --online-service FILE`; keys in `firstrun.py`, `SERVICE_FILE`; a
test build sets `test_build=1` and says so in its log, its Online tab and its notes). The file only **offers** the service: setup and
`firstrun.py` write nothing for it (the first-run log and the setup finish page name the one step). The player turns it on with one click
in the settings window's Online tab: **Use** *label* (plus **(TEST BUILD)** for a test build; `UseService` in both launchers). That click,
and only it, writes the shared `repsn.ini` (re-psn on, that server, the tab's online name or a random `Player` + 4 digits) when neither
`repsn.ini` nor `community.ini` exists in the shared folder and the game has no `repsn.ini` of its own, then adds `JSP_ROLLBACK=1` and
`JSP_ROLLBACK_RELAY` (the service's relay) to `play_settings.txt` unless it already has a `JSP_ROLLBACK` line or a rollback role key, and
adds the service's Discord application id as `JSP_DISCORD_APP_ID` unless the player made a Discord choice (a `JSP_DISCORD_APP_ID` or
`JSP_DISCORD_SERVICE` line, or `JSP_DISCORD=0`; the `JSP_DISCORD=1` line test14 wrote while it did nothing is no choice). That is "Online Battle + rollback": the game's own Online Battle > Friendly Match pairs the players and rollback runs the fight.
Existing settings are never changed; the click says what it turned on and what it kept. `--no-online-defaults` (or
`JSP_ONLINE_DEFAULTS=0`) only drops the first-run log lines. Tester guide:
[docs/TESTING_ONLINE.md](../docs/TESTING_ONLINE.md). Without these files and settings, online is off. Setting up the server: download it from the [re-psn releases](https://github.com/undecuple/re-psn/releases) (Linux, or a
Windows zip; still pre-releases) and follow its README; players need TCP and UDP 36100 on the server, and UDP between each
other or the relay. The original psnr server speaks the same protocol and still works.

The settings window's Online tab (the same tab is also in `launcher/JStarsLauncher19.cs`) sets this up without editing files: Off, re-psn (server and online name) or Community server
(a list of presets, each with an address and an online name; none is shipped; features that exist only in this port do
not work on a community server). With an `online-service.ini` the tab has the **Use** *label* button at the top (above) and, with re-psn, **Build's server** (fills in its server, for a player who keeps other settings; saved with Save). With re-psn the tab also has **Rollback netcode for
Online Battle fights** (`JSP_ROLLBACK=1` without a role key in `play_settings.txt`, on by default; untick it for the game's own netcode)
and **If the two PCs cannot connect directly, pass the match through the server (relay)** (`JSP_ROLLBACK_RELAY`), and a line at the top says what the next start does. Choosing one turns the other off in the same save. It writes `repsn.ini` and
`community.ini` in the shared folder: `%APPDATA%\PS3Recomp\` for an installed game, `<install folder>\shared\` for a
portable install, or the folder in the environment variable `PS3RECOMP_SHARED_DIR`. On the re-psn choice, **Find on LAN** broadcasts one small UDP request (port 36100) and fills the Server field from a server that
answers; the host starts re-psn with `-discover` (a build with LAN discovery; see [docs/ONLINE.md](../docs/ONLINE.md#playing-on-the-same-network-lan)).
It fills a normal `host:port`; nothing else is saved. Keys that belong to the game itself
are never changed by the launcher. The launcher sets no online environment variable other than the two rollback lines above; the game reads the files at
startup (`installer/port/jsp/jsp_online.cpp`, logging each decision on `[online]` lines) and sets the runtime's
variables from them. Re-psn and community on together: online is refused. Community on: no client yet, offline. The
game's own `repsn.ini` (in the install folder when portable, else `%APPDATA%\JSP Fan Revival\`) can also hold
`p2p_port`. `--psnr`, `--username` and the variables below, when set by hand, win over the files. Host test:
`bash installer/tools/online_settings_test.sh` (g++ only; CI runs it).

Or add to the settings file (see above) of each player:

    PS3_NET_ONLINE=1
    PSNR_SERVER=192.0.2.10:36100
    PS3_NP_ONLINE_ID=yourname

`PSNR_SERVER` is the server's address and port; `PS3_NP_ONLINE_ID` is the name other players see (up to 16 characters).
Then Main Menu > Battle Modes > Online Battle > Friendly Match (Main Menu > Online Battle with `MENU_PAGES=0`): one player uses
Create a Room, the others Search for a Room. Online fights are 2 vs 2.

Two copies on one PC need a second settings file with another name and `PS3_NET_P2P_PORT=3659` (the default is 3658),
started with `jsp-launcher.exe --settings <file>`, and their own save data: `PS3_GAMEDATA_ROOT=<folder>` in that file,
with a copy of your save folder in it.

What has been tested, and what has not (the settings reader has a host test, 21 checks; its first run in the game is not recorded here yet): two copies on one Linux PC under Proton, talking to a server on the same PC,
reached a Friendly Match room together, started the battle and played into the fight with data going both ways; first
with psnr, then with the re-psn v0.3.0 Linux release (same result). Both runs used a build of the port on ps3recomp
v0.18.0; the tree on v0.19.0 has not been re-checked online yet. Not run: the re-psn Windows build.
Not yet: Windows, two PCs, a fight to its end, Rank Match. Online Battle runs the match on the game's own netcode; rollback
netcode is in the build as a separate experimental opt-in for Free Battle (see `docs/ROLLBACK.md`), and with both on, neither starts: the game runs offline and the main menu says why.

## Checks before the build

`firstrun.py` prints one line per check, `OK`, `WARN` or `FAIL` and a code; any FAIL stops it before anything is built.

| Code | Check |
|---|---|
| D1 D2 D3 | `PS3_GAME\PARAM.SFO`, a supported title id, `PS3_GAME\USRDIR` |
| E1 E2 | `EBOOT.elf` is a decrypted PowerPC64 ELF; its size is plausible (7.6 to 67 MB, which is the 64 MiB limit in `firstrun.py`) |
| E3 | `EBOOT.elf` is a known build: the 1.00 disc EBOOT of the disc folder's region (OK). The same program code in a file padded or laid out differently by another tool: WARN, it should work. The other region's EBOOT, or a build the port does not know (game update 1.02, a digital edition, a changed file): FAIL, because the port's hooks sit at fixed places in the 1.00 program and the lift uses the disc region's code range. The table holds ids, sizes and SHA-256 hashes only (`installer/tools/eboot_ids.json`, in the shared EBOOT id table format); the setup wizard already refuses a known EBOOT of the other region. Explicit opt-in for a build the port does not know: `firstrun.py --allow-unknown-eboot` (the portable zip: `run.cmd --allow-unknown-eboot`; the installer: `jsp-setup.exe /ALLOWUNKNOWNEBOOT=1`, also kept in `build-again.cmd`) turns that FAIL into a WARN that says the build is UNSUPPORTED and names the hash prefix. It is never saved and never on by default; the other region's known EBOOT is refused with or without it |
| P1 P2 | install folder and disc folder paths: refused with `[ ] ;` (CMake cannot configure); the install folder also with `& ^ % ! "` (break the generated `.cmd` files). Spaces, `( )` and accents are fine (tested, see below) |
| S1 | free space where the build goes: FAIL under 4 GB, WARN under 10 GB (ASSUMPTION: no measured total yet) |
| T1 to T3 | The bundled llvm-mingw clang++, CMake and Ninja (`toolchain\`) |
| F1 | only when a `dev_flash` folder is given (`--devflash`): it has `sys` |
| R1 | WARN: the install folder moved since the last build; the compile tree and the build and place markers are reset (lift and SPU output holds no paths and stays) |

Each step marker (`build\markers\<step>.done`) holds a fingerprint of the step's inputs: lift and SPU jobs, the EBOOT and the lifter
tools; build, the digests of both plus the port sources, the toolkit, the compiler (Python version, size and time of
`clang++`) and the install folder; place, the build digest and the three paths. "Build again" redoes only the steps whose inputs
changed and prints which input, so a game update (another EBOOT) lifts again. A marker in the old plain format counts as stale.
`--force STEP` still redoes one step.
