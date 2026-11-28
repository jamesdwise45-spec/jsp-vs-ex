#!/usr/bin/env python3
"""Assemble the installer payload (what jsp.iss copies into {app}): a port of the game, built on the player's PC.

One tree: installer/port, the glue for the port on the ps3recomp toolkit that this repository pins, with installer/port/patches
applied to the exported toolkit (installer/tools/export_toolkit.py); today that is ps3recomp v0.19.0. The names do not change when
the toolkit does. The payload's tree.txt holds the internal id "v18", which firstrun.py reads. The earlier port (jstars/port on the
v0.15 toolkit) is no longer built: --tree legacy (or v15) exits with a pointer to the git tag legacy-v15 and issue #152.

Layout adapted from the installer of undecuple's Killzone 2 port, Project Pyrrhus (same MIT licence). The payload holds only code that
is MIT-licensed or ours: the port sources (installer/port/jsp), the ps3recomp toolkit with installer/port/patches already
applied (installer/tools/export_toolkit.py, run here when the installer is built, so the player needs no Git), the embeddable
Windows Python, firstrun.py + lift_jobs.py, the launcher, icons, NOTICE and licence texts. Never any game file, lifted code or
image in git; the compiler is the bundled llvm-mingw (toolchain.json); no Visual Studio is needed.

    python installer/tools/assemble_payload.py [--out build/installer/payload] [--repo DIR] [--python DIR]
                                               [--launcher EXE] [--art DIR] [--toolchain-cache DIR]
                                               [--tree current] [--toolkit-repo GIT_DIR] [--no-fetch]

Toolchain: llvm-mingw, CMake and Ninja come from the cache that fetch_toolchain.py filled from installer/tools/toolchain.json
(hash-pinned; each tree must carry the manifest's hash in fetched.json), minus the entries' "prune" globs, with their licence
texts in licenses/<group>/.

Needs Git on PATH and the submodule checked out (export_toolkit.py exports the pinned commit; the v18 toolkit
tag is fetched into the submodule once, on the machine that builds the installer, when it is not there yet). Refuses to finish when the
payload holds a file of a kind the game ships (.elf .bin .sfo .psarc .edat .self .sprx).
"""
import argparse
import fnmatch
import os
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
# Written into the payload root (so the portable zip has it too). The Python prints only the zip's path with --quiet.
SUPPORT_CMD = """@echo off
rem Makes jsp-support-<version>-<time>.zip (logs and settings, user name removed) on the Desktop, to attach to an issue. Nothing is sent anywhere.
chcp 65001 >nul
setlocal
set "PY=%~dp0toolchain\\python\\python.exe"
if not exist "%PY%" (
  echo The bundled Python is missing: %PY%
  if not defined JSP_NOPAUSE pause
  exit /b 2
)
rem FIX (test11 field, 2026-11-24): a bundle made mid-fight has no end of the match (the host's log stopped at 30 s). Ask to close first.
rem System32 by full path (test13): with Git's or MSYS's find.exe first on PATH, the check never matched.
"%SystemRoot%\\System32\\tasklist.exe" /fi "imagename eq jsp.exe" 2>nul | "%SystemRoot%\\System32\\find.exe" /i "jsp.exe" >nul
if not errorlevel 1 (
  echo The game is still running. Please finish the match and close the game first,
  echo so the bundle has the end of the match. Then press a key here.
  echo ^(If the game is frozen, just press a key: the bundle is made anyway.^)
  if not defined JSP_NOPAUSE pause >nul
)
set "ZIP="
for /f "usebackq delims=" %%L in (`""%PY%" -X utf8 "%~dp0support_bundle.py" --root "%~dp0." --quiet"`) do set "ZIP=%%L"
if not defined ZIP (
  echo The support bundle could not be made. Run this file from a Command Prompt to see the error.
  if not defined JSP_NOPAUSE pause
  exit /b 1
)
echo Support bundle: %ZIP%
echo Attach this one file to your issue. It holds logs and settings only, with your user name removed.
if not defined JSP_NOPAUSE explorer /select,"%ZIP%"
exit /b 0
"""

FORBIDDEN = {".elf", ".bin", ".sfo", ".psarc", ".edat", ".self", ".sprx"}
NOTICE = """J-Stars Victory VS-EX: Fan Revival
An unofficial fan project. Not affiliated with or endorsed by the game's developer or publisher.
No game files are included or downloaded: the port is built on your PC from your own copy of the game.
This program contacts no server: no update check, no crash report, no telemetry. The one exception is Online Battle
(experimental), which is off until you choose an online server in the settings window's Online tab, and Discord Rich
Presence, which is off until a Discord application is set (JSP_DISCORD_APP_ID). Online settings you already have are kept.
ONLINE-GUIDE.md says how to play online.

The game glue is the work of Tsamiuy and contributors (MIT licence, licenses/jstars-port-LICENSE.txt), built on ps3recomp by
Ned Heller (sp00nznet) and contributors (MIT licence, licenses/ps3recomp-LICENSE.txt, v0.19.0 with this project's patches).
More in licenses/jstars-port-NOTICE.md.
Python (PSF licence, toolchain/python/LICENSE.txt) is the Windows embeddable package. The build uses the bundled llvm-mingw
(LLVM: Apache-2.0 with LLVM exception; MinGW-w64 and winpthreads: see licenses/llvm-mingw/), CMake (BSD-3-Clause) and Ninja
(Apache-2.0); their licence texts are in licenses/. Nothing from Microsoft is needed or included.
Only when its box was ticked in setup: the re-psn desktop app (a separate program only you start) is in re-psn-app-v0.9.0-windows-amd64/ with its own LICENSE (MIT) and NOTICE.md.
That NOTICE.md covers its two Go programs, the only programs in that folder.
The folder's THIRD-PARTY-LICENSES.txt holds the licence texts of the Go modules built into them.
"""
def tree_bytes(p):
    return sum(f.stat().st_size for f in pathlib.Path(p).rglob("*") if f.is_file())


AVCONFIG_H = """/* libavutil/avconfig.h: generated by FFmpeg's configure; written by assemble_payload.py for x86-64 Windows (the DLLs of
   RPCS3's FFmpeg build). Only the headers are used: ps3recomp loads FFmpeg at run time. */
#ifndef AVUTIL_AVCONFIG_H
#define AVUTIL_AVCONFIG_H
#define AV_HAVE_BIGENDIAN 0
#define AV_HAVE_FAST_UNALIGNED 1
#endif /* AVUTIL_AVCONFIG_H */
"""


def ffmpeg_source(explicit, cache):
    """-> (folder with libavcodec/avcodec.h or None, what was used / why not). An explicit folder wins; else the
    ffmpeg-headers tree of fetch_toolchain.py's cache, only when it carries the manifest's hash."""
    if explicit:
        p = pathlib.Path(explicit)
        return (p, f"from {p}") if (p / "libavcodec/avcodec.h").is_file() else (None, f"no FFmpeg headers at {p}")
    sys.path.insert(0, str(ROOT / "installer/tools"))
    import fetch_toolchain as ft
    ent = next((ft.expand(c) for c in ft.load()["components"] if c.get("name") == "ffmpeg-headers"), None)
    if not ent:
        return None, "no ffmpeg-headers entry in toolchain.json"
    tree = pathlib.Path(cache) / "trees" / "ffmpeg-headers"
    if ft.read_fetched(cache).get("ffmpeg-headers", {}).get("sha256") != ent["sha256"] or not (tree / "libavcodec/avcodec.h").is_file():
        return None, "ffmpeg-headers is not in the toolchain cache with the manifest's hash (run fetch_toolchain.py)"
    return tree, f"FFmpeg {ent['version']} from the toolchain cache (sha256 {ent['sha256'][:16]})"


def collect_toolchain(cache):
    """-> (files {payload path: source}, problems) from the fetch_toolchain.py cache: llvm-mingw, CMake, Ninja (minus the
    manifest's prune globs) under toolchain/ and the licence texts under licenses/<group>/."""
    sys.path.insert(0, str(ROOT / "installer/tools"))
    import fetch_toolchain as ft
    m = ft.load()
    problems = ["manifest: " + p for p in ft.validate(m, ("https",), strict=True)]
    if problems:
        return {}, problems
    fetched = ft.read_fetched(cache)
    files, groups, lic = {}, set(), set()
    for raw in m["components"]:
        e = ft.expand(raw)
        if e.get("stage_only"):   # fetched for another step (the FFmpeg headers: ffmpeg_source), not toolchain/
            continue
        name, tree = e["name"], os.path.join(cache, "trees", e["name"])
        groups.add(e["group"])
        if fetched.get(name, {}).get("sha256") != e["sha256"] or not os.path.isdir(tree):
            problems.append(f"{name}: not in the cache with the manifest's hash (run fetch_toolchain.py)")
            continue
        if e["archive"] == "file":
            src = os.path.join(tree, e["license_file"])
            if os.path.isfile(src):
                files[f"licenses/{e['group']}/{e['license_file']}"] = src
                lic.add(e["group"])
            else:
                problems.append(f"{name}: {e['license_file']} missing in the cache")
            continue
        prune, globs = e.get("prune", []), e.get("license_globs", [])
        for d, dirs, names in os.walk(tree, followlinks=False):
            dirs[:] = sorted(x for x in dirs if not os.path.islink(os.path.join(d, x)))
            for n in sorted(names):
                p = os.path.join(d, n)
                if os.path.islink(p) or not os.path.isfile(p):
                    continue
                rel = os.path.relpath(p, tree).replace(os.sep, "/")
                if any(fnmatch.fnmatchcase(rel, g) for g in globs):
                    files[f"licenses/{e['group']}/{name}-tree-{rel.replace('/', '_')}"] = p
                    lic.add(e["group"])
                if not any(fnmatch.fnmatchcase(rel, g) for g in prune):
                    files[f"toolchain/{e['dest']}/{rel}"] = p
    problems += [f"group {g} has no licence text in the cache" for g in sorted(groups - lic)]
    return files, problems


# --tree names -> the internal id written to tree.txt (firstrun.py reads it): "v18" = installer/port. legacy/v15 are accepted only to
# print the pointer to the tag (decision 7 of the retirement plan: kept for one release, then removed).
TREE_IDS = {"current": "v18", "v19": "v18", "v18": "v18", "legacy": "v15", "v15": "v15"}
LEGACY_GONE = ("the legacy tree (jstars/port on the v0.15 toolkit) is no longer built by the installer. Its last buildable state is the "
               "git tag legacy-v15 (check it out and run this script from there); see issue #152 on Tsamiuy/jsp-vs-ex.")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--out", default=str(ROOT / "build/installer/payload"))
    ap.add_argument("--repo", default=str(ROOT), help="checkout of this repository (read only)")
    ap.add_argument("--python", default=str(ROOT / "build/installer/toolchain-cache/python"),
                    help="unpacked Windows Python embeddable package (skipped with a warning when absent)")
    ap.add_argument("--launcher", default=str(ROOT / "build/installer/jsp-launcher.exe"))
    ap.add_argument("--toolchain-cache", default=str(ROOT / "build/installer/toolchain-cache"), help="fetch_toolchain.py's cache")
    ap.add_argument("--art", default=str(ROOT / "build/installer/art"))
    ap.add_argument("--ffmpeg-headers", default="",
                    help="an FFmpeg source or headers folder (libavcodec/avcodec.h ...) whose majors match the RPCS3 DLLs (default: "
                         "the ffmpeg-headers entry of fetch_toolchain.py's cache): the payload gets libavcodec/ and libavutil/ "
                         "headers so the game is built with the opening-movie decoder (skipped with a warning when absent)")
    ap.add_argument("--tree", choices=tuple(TREE_IDS), default="current",
                    help="which port to build on the player's PC: current (the default; the port on the pinned ps3recomp toolkit, "
                         "today v0.19.0), also named v18/v19. legacy/v15 no longer build: they exit with a pointer to the tag legacy-v15.")
    ap.add_argument("--toolkit-repo", default=str(ROOT / "third_party/ps3recomp"), help="git checkout the current tree's toolkit is exported from")
    ap.add_argument("--release", default="", metavar="X.Y.Z",
                    help="a release build (release.yml passes the tag's version): must equal installer/VERSION; writes release.txt, "
                         "which the game shows in its main menu. Without it the payload has no release.txt and the game shows no version")
    ap.add_argument("--no-fetch", action="store_true", help="do not fetch the current tree's toolkit tag when the checkout lacks it")
    # FIX (review): no online service unless the packager selects one. This repository ships none and its workflows pass none.
    ap.add_argument("--online-service", default="", metavar="FILE",
                    help="ship FILE as online-service.ini: the one online service (re-psn server, optional Discord application id) this build "
                         "offers (firstrun.py read_service checks it). It is only offered: online stays off until the player clicks its "
                         "\"Use <label>\" button in the settings window's Online tab. Without it, a fresh install is offline")
    a = ap.parse_args(argv)
    a.tree = TREE_IDS[a.tree]   # tree.txt and firstrun.py use the internal id "v18"
    if a.tree == "v15":
        print(LEGACY_GONE, file=sys.stderr)
        return 2
    pub, out = pathlib.Path(a.repo), pathlib.Path(a.out)
    if out.exists():
        shutil.rmtree(out)
    (out / "licenses").mkdir(parents=True)
    (out / "VERSION.txt").write_text((ROOT / "installer/VERSION").read_text().strip() + "\n")
    if a.release:
        if a.release != (ROOT / "installer/VERSION").read_text().strip():
            sys.exit(f"--release {a.release} differs from installer/VERSION")
        (out / "release.txt").write_text(a.release + "\n")
    (out / "NOTICE.txt").write_text(NOTICE)
    if a.online_service:
        sys.path.insert(0, str(ROOT / "installer/tools"))
        import firstrun
        shutil.copy2(a.online_service, out / firstrun.SERVICE_FILE)
        svc, bad = firstrun.read_service(out)
        if bad:
            sys.exit(f"--online-service {a.online_service}: {bad}")
        print(f"online service: {svc['label']}" + (" (TEST BUILD)" if svc["test"] else "") + f", server {svc['server']}"
              + (", Discord application set" if svc["app_id"] else ""))
    shutil.copy2(ROOT / "docs/TESTING_ONLINE.md", out / "ONLINE-GUIDE.md")   # ENHANCEMENT: the online guide ships with the game (setup and portable)
    (out / "tree.txt").write_text(a.tree + "\n")
    (out / "tools").mkdir()
    for n in ("firstrun.py", "lift_jobs.py", "rpcs3_locate.py", "rpcs3_wizard.py"):   # the last two: the wizard's RPCS3 page unpacks them to its temp folder
        shutil.copy2(ROOT / "installer/tools" / n, out / "tools" / n)
    shutil.move(out / "tools" / "firstrun.py", out / "firstrun.py")
    shutil.copy2(ROOT / "installer/tools/eboot_ids.json", out / "eboot_ids.json")   # known EBOOT builds, read by firstrun.py (check E3)
    # the Start-menu "Make a support bundle" entry: support_bundle.py sits beside firstrun.py (it imports scrub() from it)
    shutil.copy2(ROOT / "installer/tools/support_bundle.py", out / "support_bundle.py")
    # the "Add to Steam" box on the installer's last page runs this with the bundled Python
    shutil.copy2(ROOT / "installer/tools/steam_shortcut.py", out / "steam_shortcut.py")
    (out / "support-bundle.cmd").write_bytes(SUPPORT_CMD.replace("\r\n", "\n").replace("\n", "\r\n").encode("ascii"))
    # the "EX" for the title logo (toolkit patch 0006), drawn here; firstrun.py places it next to JStarsRecomp.exe
    r = subprocess.run([sys.executable, "-I", str(ROOT / "installer/tools/ex_logo_art.py"), str(out / "ex_logo_A.rgba")],
                       capture_output=True, text=True)
    if r.returncode:
        print("ex_logo_art failed (it needs Pillow and numpy):\n" + r.stdout + r.stderr, file=sys.stderr)
        return 1
    print(r.stdout.strip())
    # the art of the in-game Port Settings page (toolkit patches 2516-2518; on by default, JSP_PORT_MENU=0 turns it off): the two menu labels and the glyph atlas,
    # drawn here from Fira Sans Heavy Italic (SIL OFL 1.1; the font file is not in the repository, see menu_label_art.py)
    for tool in ("menu_label_art.py", "menu_font_art.py"):
        r = subprocess.run([sys.executable, "-I", str(ROOT / "installer/tools" / tool), str(out)], capture_output=True, text=True)
        if r.returncode:
            print(f"{tool} failed (it needs Pillow, numpy and build/installer/fonts/FiraSans-HeavyItalic.ttf):\n" + r.stdout + r.stderr, file=sys.stderr)
            return 1
        print(r.stdout.strip())
    # the settings window (C# 5 source; setup and firstrun.py compile it on the player's PC with Windows' own csc)
    shutil.copy2(pub / "launcher/JStarsLauncher.cs", out / "tools" / "jsp-settings.cs")
    shutil.copy2(a.launcher, out / "jsp-launcher.exe")
    for n in ("setup", "launcher", "uninstall"):
        shutil.copy2(pathlib.Path(a.art) / f"jsp-{n}.ico", out / f"jsp-{n}.ico")
    shutil.copy2(pub / "LICENSE", out / "licenses/jstars-port-LICENSE.txt")
    shutil.copy2(pub / "NOTICE.md", out / "licenses/jstars-port-NOTICE.md")
    # the glue (installer/port/jsp) and the pinned toolkit with installer/port/patches applied
    shutil.copytree(ROOT / "installer/port/jsp", out / "port")
    # The lift manifest and verifier travel with the glue; a partial payload
    # must not fall back to a manually asserted LOD entry-hook capability.
    for required in ("lift_lod_hooks.json", "lift_game_hooks.json", "lod_hooks.py"):
        if not (out / "port" / required).is_file():
            sys.exit(f"incomplete port payload: missing {required}")
    sys.path.insert(0, str(ROOT / "installer/tools"))
    import export_toolkit
    try:
        names = export_toolkit.export(a.toolkit_repo, out / "ps3recomp", fetch=not a.no_fetch)
    except RuntimeError as e:
        print("export_toolkit failed:\n" + str(e), file=sys.stderr)
        return 1
    print(f"ps3recomp {export_toolkit.TAG} exported, {len(names)} patches applied")
    shutil.copy2(out / "ps3recomp/LICENSE", out / "licenses/ps3recomp-LICENSE.txt")
    (out / "cmake").mkdir()
    shutil.copy2(ROOT / "installer/tools/llvm-mingw.cmake", out / "cmake/llvm-mingw.cmake")
    tfiles, tprob = collect_toolchain(os.path.abspath(a.toolchain_cache))
    if tprob:
        print("toolchain: " + "\n  ".join(tprob), file=sys.stderr)
        return 1
    for dest, src in sorted(tfiles.items()):
        (out / dest).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, out / dest)
    fh, fwhy = ffmpeg_source(a.ffmpeg_headers, os.path.abspath(a.toolchain_cache))
    if fh:   # headers only (LGPL 2.1+); the DLLs come from the player's RPCS3 at install time
        for lib in ("libavcodec", "libavutil"):
            for h in (fh / lib).rglob("*.h"):
                dst = out / "ffmpeg/include" / h.relative_to(fh)
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(h, dst)
        cfg = out / "ffmpeg/include/libavutil/avconfig.h"
        if not cfg.is_file():   # made by FFmpeg's configure, so a source tree has none: the values for x86-64 Windows
            cfg.write_text(AVCONFIG_H, newline="\n")
        lic = next((fh / n for n in ("COPYING.LGPLv2.1", "LICENSE.md") if (fh / n).is_file()), None)
        if lic:
            shutil.copy2(lic, out / "licenses/ffmpeg-COPYING.LGPLv2.1.txt")
        print(f"ffmpeg headers: {fwhy}")
        majors = []   # the majors the DLLs of the player's RPCS3 must have (firstrun.py check M1 compares them at install time)
        for rel, key, dll in (("libavcodec/version_major.h", "LIBAVCODEC_VERSION_MAJOR", "avcodec"),
                              ("libavutil/version.h", "LIBAVUTIL_VERSION_MAJOR", "avutil")):
            try:
                words = [l.split() for l in (out / "ffmpeg/include" / rel).read_text(errors="replace").splitlines()]
                majors.append(next(f"{dll}-{w[2]}.dll" for w in words if len(w) >= 3 and w[:2] == ["#define", key] and w[2].isdigit()))
            except (OSError, StopIteration):
                majors.append(f"{dll}-?.dll")
        print("ffmpeg DLLs the player's RPCS3 must have: " + ", ".join(majors))
    else:
        print(f"WARNING: {fwhy}: the game is built without the movie decoder (the opening movie stays black)", file=sys.stderr)
    py = pathlib.Path(a.python)
    if (py / "python.exe").is_file():
        shutil.copytree(py, out / "toolchain/python", ignore=shutil.ignore_patterns("__pycache__"))
    else:
        print(f"WARNING: no Windows Python at {py}: the payload has no toolchain/python", file=sys.stderr)
    bad = [str(p.relative_to(out)) for p in out.rglob("*") if p.suffix.lower() in FORBIDDEN]
    if bad:
        print("payload holds game-like files: " + " ".join(bad[:20]), file=sys.stderr)
        return 1
    files = [p for p in out.rglob("*") if p.is_file()]
    print(f"payload {out}: {len(files)} files, {tree_bytes(out) / 1e6:.1f} MB")
    for d in sorted(p for p in out.iterdir()):
        print(f"  {d.name:16} {tree_bytes(d) / 1e6 if d.is_dir() else d.stat().st_size / 1e6:8.2f} MB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
