#!/usr/bin/env python3
"""First-run build step of the installer: builds this repository's J-Stars port on the player's PC.

Layout (checks, then resumable steps with markers) adapted from the installer of undecuple's Killzone 2 port, Project Pyrrhus (same MIT
licence). The build recipe is this repository's (installer/port: ps3recomp v0.19.0 with installer/port/patches applied when the
installer is built, ppu_loader + ppu_lifter, SPU jobs; the earlier v0.15 recipe is in the git tag legacy-v15). The compiler is the bundled
llvm-mingw with CMake and Ninja (toolchain/, hash-pinned in installer/tools/toolchain.json; nothing from Microsoft is needed). Nothing is downloaded and no server is contacted; no game file is ever part of the payload.

    python firstrun.py --root APP --disc DISC_FOLDER --eboot EBOOT.elf [--devflash DIR] --hdd0 DIR [--log FILE | --logdir DIR]
                       [--until checks|lift|spu|build|all] [--toolchain DIR] [--jobs N] [--force STEP]

Steps (each leaves build/markers/<step>.done holding a fingerprint of its inputs and the list of files it left; a re-run skips a
finished step whose inputs are unchanged and whose files are all still there, and says which input changed or which file is missing
otherwise; a marker in the old plain format counts as stale):
  checks  preflight, one line per check: "OK code ...", "WARN code ..." or "FAIL code ..." (codes in PREFLIGHT below)
  lift    PPU: ppu_loader.py, ppu_lifter.py  -> build/analysis, build/recompiled   (the SETUP.md pipeline; the v18 tree adds find_functions.py)
  spu     the 18 JOBCRT jobs embedded in the EBOOT -> build/spu (lift_jobs.py: scan, wrap, lift, spu_workloads.c)
  build   cmake + ninja with the bundled llvm-mingw (cmake/llvm-mingw.cmake; the same commands in build/build-port.cmd) -> build/port/JStarsRecomp.exe
  place   game/JStarsRecomp.exe, game/EBOOT.elf, game/run/, paths.txt for the launcher
The tree is written by assemble_payload.py into <root>/tree.txt: "v18" (installer/port: the glue in port/, the ps3recomp v0.19.0
toolkit with installer/port/patches applied, exe jsp.exe), the only one; a missing or other tree.txt stops with an error (the v15 tree is retired: tag legacy-v15).
Exit code 0 when everything asked for passed. The last line is "RESULT: ...". The log (--log) is appended to.

Portable zip (layout of --interactive --portable adapted from the same installer):

    python firstrun.py --interactive --portable [--root DIR] [--until STEP] [--log FILE]

run.cmd starts this. It asks for the disc folder and the decrypted EBOOT.elf, runs the same checks as the
installer pages and runs the steps (the compiler is bundled: no question about it).
The answers are kept in <root>/jsp-install.ini (paths inside the folder as @APP@/...), so a second start asks nothing that is still
valid. Saves (hdd0), logs, build and settings stay inside the folder. Moving or renaming the folder after the first run is fine:
paths inside it are stored relative (@APP@), the launcher expands them, and a CMake cache of the old place is dropped before a
rebuild. jsp-install.ini [install] portable=1 (written by this mode, or by the installer's Portable task) puts hdd0 and
play_settings.txt in the install folder; otherwise they are in the JSP Fan Revival folder of APPDATA.
"""
import argparse
import configparser
import hashlib
import importlib.util
import json
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import time

# ======================================================================================================================
# GAME PROFILE: every J-Stars-specific value of this file is in this block, the disc and file checks (check_disc, check_eboot) and
# the "place" step's paths.txt lines. Key names follow the shared installer profile draft (product_name, short_name, titles,
# toolchains, steps); the rest of the file (preflight framework, path rules, step fingerprints, logs) names no game.
# ======================================================================================================================
PROFILE = {
    "product_name": "J-Stars Victory VS-EX: Fan Revival",
    "short_name": "JSP Fan Revival",          # also the %APPDATA% folder and the install folder name (installer/jsp.iss AppDirName)
    "titles": {"BLUS31519": "US", "BLES02136": "EU"},   # one port for both regions
    "toolchains": ["vs-buildtools"],           # llvm-mingw is not wired up here
    "steps": ["lift", "spu_jobs", "build", "place"],
    # End of the last executable section per region (the region's ELF section table): .rodata and the SPU job images follow in the same
    # segment and must not be lifted as code. ASSUMPTION: only the US disc has been built so far; EU uses the same flow with its own value.
    "code_end": {"US": "0x734330", "EU": "0x734528"},
    "elf_min_bytes": 0x734528,                # the larger code_end: a file shorter than that cannot hold the code the lifter is told to lift
    "elf_max_bytes": 64 << 20,                # ASSUMPTION: the US file is 9.7 MB; far beyond that is not this game's EBOOT
    "exe": "JStarsRecomp.exe",
    "game_title_env": "J-Stars Victory VS+",  # PS3_TITLE in paths.txt
}
TITLE_IDS = PROFILE["titles"]
CODE_END = PROFILE["code_end"]
EXE = PROFILE["exe"]
TOC = "0x8d3888"          # r2 of the lifted code (both regions); the v18 lifter takes it as --toc
INSN_PATCHES = "lift_insn_patches.json"   # in the port folder: instruction patches the v0.19 lifter emits behind a switch (US 1.00 code only)
FFMPEG_DLL_FAMILIES = ("avcodec", "avutil", "swresample")   # the movie decoder DLLs place copies (ffmpeg_dll_names)
PORT_MENU_ART = ("menu_training_off.rgba", "menu_training_on.rgba", "menu_port_settings_off.rgba", "menu_port_settings_on.rgba", "menu_font.jmf")
TREE_EXE = {"v18": "jsp.exe"}   # the only tree; the v15 tree (exe EXE) is no longer built, see tag legacy-v15
# ======================================================================================================================
STEPS = ["checks", "lift", "spu", "build", "place"]
WIN = os.name == "nt"

_log = None
LOGS_KEPT = 5


def scrub(text):
    """Replace the user's profile folder with %USERPROFILE% (a log is pasted into bug reports; the user name is in that path).
    Case-insensitive, both slash kinds."""
    homes = {os.environ.get("USERPROFILE", ""), str(pathlib.Path.home())}
    for h in sorted((x for x in homes if len(x) > 3), key=len, reverse=True):
        # One pass over the text (a build log can be tens of MB with thousands of copies of the path).
        # The drive colon may also be "_": CMake names object files after the source path (CMakeFiles/x.dir/C_/Users/...).
        pat = "".join(r"[\\/]" if c in "\\/" else "[:_]" if c == ":" else re.escape(c) for c in h)
        text = re.sub(pat, "%USERPROFILE%", text, flags=re.IGNORECASE)
    return text


def scrub_file(path):
    """The same for a command's log file after it ran (build output echoes full paths)."""
    p = pathlib.Path(path)
    try:
        b = p.read_bytes()
        t = b.decode("utf-8", "replace")
        n = scrub(t)
        if n != t:
            p.write_bytes(n.encode("utf-8"))
    except OSError:
        pass


def say(msg):
    msg = scrub(msg)
    print(msg, flush=True)
    if _log:
        _log.write(msg + "\n")
        _log.flush()


def open_logdir(d):
    """logs/firstrun-YYYYmmdd-HHMMSS.log in d; the newest LOGS_KEPT stay (this one included)."""
    d = pathlib.Path(d)
    d.mkdir(parents=True, exist_ok=True)
    old = sorted(d.glob("firstrun-*.log"), key=lambda f: f.name)
    for f in old[:max(0, len(old) - (LOGS_KEPT - 1))]:
        try:
            f.unlink()
        except OSError:
            pass
    return d / f"firstrun-{time.strftime('%Y%m%d-%H%M%S')}.log"


APP = "@APP@"           # stands for the install folder in paths.txt and jsp-install.ini (the launcher expands it)
INI = "jsp-install.ini"
APPDIR = "JSP Fan Revival"


def norm(p):
    """A comparable spelling of a path: forward slashes, no trailing slash, case-folded on Windows."""
    p = str(p).replace("\\", "/").rstrip("/")
    return p.lower() if WIN else p


def pack_path(p, root):
    """A path inside the install folder is stored as @APP@/rel so the folder can be moved or renamed."""
    if not p:
        return ""
    p = str(p)
    r = str(root).replace("\\", "/").rstrip("/")
    q = p.replace("\\", "/")
    if norm(q) == norm(r):
        return APP
    if norm(q).startswith(norm(r) + "/"):
        return APP + q[len(r):]
    return p


def unpack_path(s, root):
    s = (s or "").strip()
    if s.startswith(APP):
        rest = s[len(APP):].lstrip("/\\")
        return str(pathlib.Path(root) / rest) if rest else str(root)
    return s


def read_ini(root):
    cp = configparser.ConfigParser(interpolation=None)
    cp.optionxform = str
    f = pathlib.Path(root) / INI
    if f.is_file():
        try:
            cp.read(f, encoding="utf-8-sig")
        except configparser.Error:
            pass
    return cp


def ini_get(cp, key, default=""):
    return cp.get("install", key, fallback=default) if cp.has_section("install") else default


def write_ini(root, cp):
    f = pathlib.Path(root) / INI
    with open(f, "w", encoding="utf-8", newline="") as fh:
        for sec in cp.sections():
            fh.write(f"[{sec}]\r\n" if WIN else f"[{sec}]\n")
            for k, v in cp.items(sec):
                fh.write(f"{k}={v}\r\n" if WIN else f"{k}={v}\n")


def is_portable(root, flag=False):
    return bool(flag) or ini_get(read_ini(root), "portable", "0") == "1"


def data_dir(root, portable):
    """Where saves (hdd0) and play_settings.txt live: the install folder when portable, else %APPDATA%\\JSP Fan Revival."""
    ad = os.environ.get("APPDATA")
    return pathlib.Path(root) if portable or not ad else pathlib.Path(ad) / APPDIR


# ---------------------------------------------------------------- inputs
def sfo_field(path, key):
    """One value of a PARAM.SFO (header: magic, version, key table, data table, count; 16-byte entries); '' if absent."""
    d = pathlib.Path(path).read_bytes()
    if len(d) < 20 or d[:4] != b"\0PSF":
        return ""
    kt, dt, n = struct.unpack_from("<III", d, 8)
    for i in range(min(n, 200)):
        ko, _fmt, ln, _mx, do = struct.unpack_from("<HHIII", d, 20 + 16 * i)
        k = d[kt + ko:d.index(b"\0", kt + ko)].decode("ascii", "replace")
        if k == key:
            return d[dt + do:dt + do + ln].split(b"\0")[0].decode("ascii", "replace")
    return ""


# Preflight codes (one line each: "OK code text", "WARN code text" or "FAIL code text"):
#   D1 PARAM.SFO  D2 title id  D3 PS3_GAME\\USRDIR   E1 decrypted ELF  E2 ELF size  E3 known build   T1-T3 bundled toolchain   F1 dev_flash
#   P1 install folder path  P2 disc folder path       S1 free space    R1 install folder moved (build tree reset)
BAD_PATH_CHARS = "[];"          # break CMake's configure (list separators); refused in the install and disc paths
BAD_SCRIPT_CHARS = '&^%!"'      # break the generated .cmd files (cmd.exe metacharacters); refused in the install path
ELF_MIN_BYTES, ELF_MAX_BYTES = PROFILE["elf_min_bytes"], PROFILE["elf_max_bytes"]
FREE_FAIL_GB, FREE_WARN_GB = 4, 10   # ASSUMPTION: lifted C++ about 200 MB plus objects; no measured total yet


def path_problems(path, what):
    """[(code-less message)] for characters in `path` that break CMake or the generated scripts."""
    out = []
    bad = sorted({c for c in str(path) if c in BAD_PATH_CHARS})
    if bad:
        out.append(f"{what} contains {' '.join(bad)} (CMake cannot configure with these in a path): move it to a folder without them")
    bad = sorted({c for c in str(path) if c in BAD_SCRIPT_CHARS})
    if bad and what == "install folder":
        out.append(f"{what} contains {' '.join(bad)} (the generated build scripts break on these): choose another install folder")
    return out


def check_paths(root, disc):
    out = []
    for code, what, p in (("P1", "install folder", root), ("P2", "disc folder", disc)):
        bad = path_problems(p, what)
        out.append(("FAIL", code, bad[0]) if bad else ("OK", code, f"{what} path is usable"))
    return out


def check_space(root):
    p = pathlib.Path(root).resolve()
    while not p.exists() and p.parent != p:
        p = p.parent
    free = shutil.disk_usage(p).free / 2 ** 30
    if free < FREE_FAIL_GB:
        return [("FAIL", "S1", f"{free:.1f} GB free where the build goes; at least {FREE_FAIL_GB} GB is needed")]
    if free < FREE_WARN_GB:
        return [("WARN", "S1", f"{free:.1f} GB free; {FREE_WARN_GB} GB or more is recommended")]
    return [("OK", "S1", f"{free:.0f} GB free")]


def disc_root(disc):
    """The folder that holds PS3_GAME; the PS3_GAME folder itself is accepted too (as the installer page does)."""
    d = pathlib.Path(str(disc).strip().strip('"'))
    if not (d / "PS3_GAME" / "PARAM.SFO").is_file() and (d / "PARAM.SFO").is_file() and d.name.upper() == "PS3_GAME":
        return d.parent
    return d


def ffmpeg_include(root):
    """The FFmpeg headers the payload ships (installer/tools/assemble_payload.py --ffmpeg-headers), or None. With them the toolkit
    is built with PS3RECOMP_FFMPEG_RUNTIME: it decodes the opening movie through FFmpeg DLLs loaded at run time."""
    inc = pathlib.Path(root) / "ffmpeg" / "include"
    return inc if (inc / "libavcodec" / "avcodec.h").is_file() else None


def ffmpeg_dll_names(inc):
    """The DLL names the runtime loads: avcodec-<major>.dll, avutil-<major>.dll (the majors of the shipped headers; only those
    match the structs it reads), and swresample-*.dll that avcodec needs beside it."""
    def major(rel, key):
        try:
            for line in (inc / rel).read_text(errors="replace").splitlines():
                parts = line.split()
                if len(parts) >= 3 and parts[0] == "#define" and parts[1] == key and parts[2].isdigit():
                    return parts[2]
        except OSError:
            pass
        return None
    c = major("libavcodec/version_major.h", "LIBAVCODEC_VERSION_MAJOR")
    u = major("libavutil/version.h", "LIBAVUTIL_VERSION_MAJOR")
    return [n for n in (c and f"avcodec-{c}.dll", u and f"avutil-{u}.dll") if n]


def check_movie(root, rpcs3):
    """M1 (WARN only): can the opening movie be decoded? The FFmpeg DLLs come from the player's RPCS3 folder (RPCS3 ships them)."""
    inc = ffmpeg_include(root)
    if not inc:
        return [("WARN", "M1", "movie decoder: this build has no FFmpeg headers, the opening movie stays black")]
    names = ffmpeg_dll_names(inc)
    if not rpcs3:
        return [("WARN", "M1", "movie decoder: no RPCS3 folder given, the opening movie stays black (it needs " + ", ".join(names) + " from RPCS3)")]
    miss = [n for n in names if not (pathlib.Path(rpcs3) / n).is_file()]
    if miss:
        return [("WARN", "M1", f"movie decoder: {', '.join(miss)} not in the RPCS3 folder {rpcs3} (another RPCS3 version?), the opening movie stays black")]
    return [("OK", "M1", "movie decoder: " + ", ".join(names) + " from the RPCS3 folder")]


def check_flash(df):
    """Only when a dev_flash folder is given: the game reads nothing from it (tested 2026-11-04 with an empty folder: menus, a
    fight, sound), so neither the installer nor the portable zip asks for one any more."""
    ok = bool(df) and (pathlib.Path(df) / "sys").is_dir()
    return ("OK" if ok else "FAIL", "F1", f"dev_flash folder {df or '(none)'}" + ("" if ok else " has no sys folder"))


# ---- GAME CHECKS (profile): the disc layout and the EBOOT ----
def check_disc(disc):
    disc = disc_root(disc)
    sfo = disc / "PS3_GAME" / "PARAM.SFO"
    if not sfo.is_file():
        return [("FAIL", "D1", f"{sfo} is missing: pick the folder that holds PS3_GAME")], ""
    out = [("OK", "D1", "PARAM.SFO found")]
    tid = sfo_field(sfo, "TITLE_ID")
    out.append(("OK" if tid in TITLE_IDS else "FAIL", "D2", f"TITLE_ID {tid or '(none)'}" + (f" ({TITLE_IDS[tid]})" if tid in TITLE_IDS else
                                                                          ": supported are " + " and ".join(TITLE_IDS))))
    out.append(("OK" if (disc / "PS3_GAME" / "USRDIR").is_dir() else "FAIL", "D3", "PS3_GAME\\USRDIR"))
    return out, tid


def disc_read_only(disc):
    """True when the disc folder is on a read-only drive, so a decrypted EBOOT.elf cannot be made beside the EBOOT.BIN there.
    (1) Windows: the drive is a CD/DVD type (a disc or a mounted image), GetDriveTypeW, nothing written. (2) Any drive, only called once
    the EBOOT.elf is missing: a file with a name that does not exist yet is created in PS3_GAME/USRDIR (exclusive) and deleted at once;
    if it cannot be created the drive is write-protected. A folder's read-only attribute is not used: Explorer sets it on writable folders."""
    if not disc:
        return False
    if os.name == "nt":
        import ctypes
        drive = os.path.splitdrive(os.path.abspath(disc))[0]
        if drive and ctypes.windll.kernel32.GetDriveTypeW(drive + "\\") == 5:    # DRIVE_CDROM
            return True
    d = pathlib.Path(disc) / "PS3_GAME" / "USRDIR"
    probe = d / "jsp-setup-write-test.tmp"
    if not d.is_dir() or probe.exists():
        return False
    try:
        os.close(os.open(probe, os.O_CREAT | os.O_EXCL | os.O_WRONLY))
    except OSError:
        return True
    probe.unlink()
    return False


READONLY_HINT = ("the disc folder is on a read-only drive (a disc or a mounted image), so the decrypted EBOOT.elf cannot be made there; "
                 "copy EBOOT.BIN from PS3_GAME\\USRDIR to a normal folder, make EBOOT.elf from that copy (from your own copy, see RPCS3 "
                 "and its documentation), then pass it as --eboot")


def known_eboots():
    """The entries of eboot_ids.json beside this file (shared EBOOT id table format); [] when it is missing or unreadable."""
    try:
        return json.loads((pathlib.Path(__file__).resolve().parent / "eboot_ids.json").read_text(encoding="utf-8"))["entries"]
    except (OSError, ValueError, KeyError):
        return []


def segment_hash(data):
    """sha256 over the ELF's loadable segments, the bytes the lifter reads: for each program header in file order with p_type
    PT_LOAD (1) and a non-zero p_filesz or p_memsz, the 8-byte big-endian p_vaddr, p_filesz and p_memsz, then its p_filesz bytes at
    p_offset (the shared EBOOT id table definition). Another tool may pad or lay out the file differently; the program stays the same. '' if the headers are bad."""
    try:
        phoff, = struct.unpack_from(">Q", data, 0x20)
        phentsize, phnum = struct.unpack_from(">HH", data, 0x36)
        if phentsize != 56 or phnum > 64:
            return ""
        h = hashlib.sha256()
        for i in range(phnum):
            p_type, _fl, off, va, _pa, fs, ms, _al = struct.unpack_from(">IIQQQQQQ", data, phoff + 56 * i)
            if p_type != 1 or not (fs or ms):
                continue
            if off + fs > len(data):
                return ""
            h.update(struct.pack(">QQQ", va, fs, ms))
            h.update(data[off:off + fs])
        return h.hexdigest()
    except struct.error:
        return ""


def eboot_path_hint(path):
    """Hint for an unknown build: a path under an RPCS3 dev_hdd0\\game\\<id>\\ folder is most likely the update's EBOOT."""
    if path and re.search(r"dev_hdd0[\\/]+game[\\/]+[^\\/]+[\\/]", str(path), re.I):
        return ("This path is inside an RPCS3 dev_hdd0 game folder, so it is likely the update's EBOOT. Pick the EBOOT.elf made from the "
                "disc's PS3_GAME\\USRDIR\\EBOOT.BIN instead (from your own copy, see RPCS3 and its documentation)")
    return ("Check which EBOOT.elf was chosen in setup (for Build again, the --eboot path in build-again.cmd): it must be the one made "
            "from your disc's EBOOT.BIN")


def identify_eboot(data, tid=None, allow_unknown=False, path=None):
    """Check E3: which known build the ELF bytes are. OK: a known EBOOT of the disc's region. WARN: the same program as a known one in a
    file laid out differently (another tool), it should work. FAIL: a known EBOOT of the other region (the lift takes the code
    range of the disc's region, so it would lift wrong), or a build this port does not know: its hooks sit at fixed addresses of the
    1.00 code, so an update, another edition or a changed file would not run. The messages name the file checked (path, when given) and its full SHA-256, so a wrong file is easy to spot.
    allow_unknown (--allow-unknown-eboot, an explicit opt-in): a build this port does not know becomes a WARN that says it is unsupported;
    a known EBOOT of the other region stays a FAIL with or without it."""
    whole = hashlib.sha256(data).hexdigest()
    of = f"the file checked is {path}, SHA-256 {whole}" if path else f"SHA-256 {whole}"
    known = known_eboots()
    if not known:
        return ("FAIL", "E3", "eboot_ids.json, the list of known EBOOT builds, is missing beside firstrun.py: the install is incomplete, run setup again")
    hit = next((e for e in known if e["sha256"] == whole), None)
    how = "the file"
    if hit is None:
        seg = segment_hash(data)
        hit = next((e for e in known if seg and e["segment_sha256"] == seg), None)
        how = "the program code"
    if hit is None and allow_unknown:
        return ("WARN", "E3", f"UNSUPPORTED build: this EBOOT.elf is not one this port knows ({of}); you asked to go on "
                              "(--allow-unknown-eboot). The port's hooks sit at fixed places in the 1.00 disc program, so the build may fail or "
                              "the game may misbehave; problems with this file are not supported")
    if hit is None:
        return ("FAIL", "E3", f"this EBOOT.elf is not a build this port knows ({of}): it may be from game update 1.02, a "
                              "digital edition or a changed file. Setup supports the 1.00 disc EBOOT of " + " or ".join(TITLE_IDS) +
                              ", made without the update installed, because the port's hooks sit at fixed places in that program. "
                              "To try it anyway at your own risk, run again with --allow-unknown-eboot. " + eboot_path_hint(path))
    name = f"J-Stars Victory VS+ {hit['app_ver'].lstrip('0')}, {hit['region']} disc ({hit['title_id']})"
    if tid and tid != hit["title_id"]:
        return ("FAIL", "E3", f"this EBOOT.elf is from the {hit['region']} disc ({hit['title_id']}), but the disc folder is the "
                              f"{TITLE_IDS.get(tid, '?')} disc ({tid}). Use the EBOOT.elf made from the same copy as the disc folder")
    if how == "the file":
        return ("OK", "E3", name + (" (matches the disc folder)" if tid else ""))
    return ("WARN", "E3", f"{name}: the program code matches, but the file differs from the known one ({of}), for "
                          "example padded or laid out differently by another tool. It should work; if the build fails, make the EBOOT.elf "
                          "again from your own copy")


def check_eboot(path, disc=None, tid=None, allow_unknown=False):
    p = pathlib.Path(path)
    if not p.is_file():
        return [("FAIL", "E1", f"{p} is missing" + (f": {READONLY_HINT}" if disc_read_only(disc) else ""))]
    size = p.stat().st_size
    h = p.read_bytes()[:20] if size >= 20 else b""
    if h[:4] == b"SCE\0":
        return [("FAIL", "E1", "this is the encrypted EBOOT.BIN; setup needs the decrypted EBOOT.elf (see RPCS3 and its documentation)")]
    ok = len(h) == 20 and h[:4] == b"\x7fELF" and h[4] == 2 and h[5] == 2 and h[18:20] == b"\0\x15"
    out = [("OK" if ok else "FAIL", "E1", f"{p}: decrypted PowerPC64 ELF" if ok else f"{p}: not a PlayStation 3 (PowerPC64) ELF program")]
    if ok:
        lvl = "OK" if ELF_MIN_BYTES <= size <= ELF_MAX_BYTES else "FAIL"
        out.append((lvl, "E2", f"size {size / 1e6:.1f} MB" + ("" if lvl == "OK" else
                    f" is outside {ELF_MIN_BYTES / 1e6:.1f} to {ELF_MAX_BYTES / 1e6:.0f} MB: cut off or not this game's EBOOT")))
        if lvl == "OK":
            out.append(identify_eboot(p.read_bytes(), tid, allow_unknown, p))
    return out


def exe(n):
    return n + (".exe" if WIN else "")


def toolchain_paths(tc):
    """The bundled tools (payload toolchain/): llvm-mingw's clang wrapper, CMake and Ninja."""
    tc = pathlib.Path(tc)
    return {"T1 llvm-mingw clang": tc / "llvm-mingw" / "bin" / exe("x86_64-w64-mingw32-clang++"),
            "T2 cmake": tc / "cmake" / "bin" / exe("cmake"),
            "T3 ninja": tc / "ninja" / exe("ninja")}


def check_toolchain(tc):
    return [("OK" if p.is_file() else "FAIL", k.split()[0],
             f"{' '.join(k.split()[1:])}: {p}" + ("" if p.is_file() else " is missing (the install is incomplete: run setup again)"))
            for k, p in toolchain_paths(tc).items()]


# ---------------------------------------------------------------- markers and process helper
def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def tree_hash(path, skip=("__pycache__",)):
    """sha256 over the relative names and contents of the files under path (one file or a folder); '' when absent."""
    p = pathlib.Path(path)
    if not p.exists():
        return ""
    h = hashlib.sha256()
    files = [p] if p.is_file() else sorted(f for f in p.rglob("*") if f.is_file() and not any(x in f.parts for x in skip))
    for f in files:
        h.update((f.name if p.is_file() else f.relative_to(p).as_posix()).encode() + b"\0")
        h.update(sha(f).encode())
    return h.hexdigest()


def digest(d):
    return hashlib.sha256(json.dumps(d, sort_keys=True).encode()).hexdigest()[:16]


MARKER_TAG = "fp1 "     # a marker is "fp1 " + JSON of the step's inputs; anything else is an old plain marker and counts as stale
OUTPUTS_KEY = "_outputs"   # in the marker's JSON: the files the step left (paths relative to the install folder), not an input


def payload_tree(root):
    """'v18' when <root>/tree.txt says so. A missing or unknown tree.txt is an error, not a guess: this firstrun.py only knows the
    v18 recipe, and a payload of the retired v15 tree (git tag legacy-v15, issue #152) has its own firstrun.py."""
    f = pathlib.Path(root) / "tree.txt"
    try:
        v = f.read_text().split()[0]
    except (OSError, IndexError):
        v = ""
    if v not in TREE_EXE:
        sys.exit(f"{f}: missing or unknown tree id {v!r}; this firstrun.py builds only the v18 tree (the v15 tree is retired, see tag legacy-v15)")
    return v


class Ctx:
    def __init__(self, a, region, tid):
        self.a, self.region, self.tid = a, region, tid
        self.root = pathlib.Path(a.root)
        self.build = self.root / "build"
        self.tools = self.root / "ps3recomp" / "tools"
        self.eboot = pathlib.Path(a.eboot)
        self.py = [sys.executable, "-X", "utf8"]
        self._cache = {}
        self.tree = payload_tree(self.root)
        self.exe = TREE_EXE[self.tree]

    def cached(self, key, fn):
        if key not in self._cache:
            self._cache[key] = fn()
        return self._cache[key]

    def toolchain_id(self):
        """Python version and the size and time of the bundled clang++: a changed compiler rebuilds."""
        cl = toolchain_paths(self.a.toolchain)["T1 llvm-mingw clang"]
        st = f"{cl.stat().st_size}:{int(cl.stat().st_mtime)}" if cl.is_file() else "none"
        return f"python {sys.version.split()[0]}; llvm-mingw clang++ {st}"

    def inputs(self, step):
        """The named inputs of a step; the dependent steps include the digest of the steps before them."""
        eb = self.cached("eboot", lambda: sha(self.eboot))
        tools = self.cached("tools", lambda: tree_hash(self.tools))
        if step == "lift":
            return {"eboot": eb, "region": self.region, "code_end": CODE_END[self.region], "toolkit_tools": tools, "tree": "v18",
                    "lift_recipe": sha(__file__), "lod_hooks": lod_hook_plan(self), "game_hooks": self.cached("game_hooks", lambda: sha(game_hooks_file(self)) if game_hooks_file(self).is_file() else "absent"),
                    **({"insn_patches": self.cached("insn_patches", lambda: sha(insn_patches(self)))} if insn_patches(self) else {})}
        if step == "spu":
            return {"eboot": eb, "toolkit_tools": tools, "lift_jobs": self.cached("lift_jobs", lambda: tree_hash(self.root / "tools" / "lift_jobs.py"))}
        if step == "build":
            return {"lift": digest(self.inputs("lift")), "spu": digest(self.inputs("spu")),
                    "port_sources": self.cached("port", lambda: tree_hash(self.root / "port")),
                    "toolkit": self.cached("toolkit", lambda: tree_hash(self.root / "ps3recomp")),
                    "toolchain": self.cached("tc", self.toolchain_id), "install_folder": str(self.root).lower(),
                    "ffmpeg": self.cached("ffmpeg", lambda: tree_hash(self.root / "ffmpeg") if (self.root / "ffmpeg").is_dir() else "")}
        cs = self.root / "tools" / "jsp-settings.cs"   # the settings window place builds: a changed source rebuilds it
        return {"build": digest(self.inputs("build")), "disc": str(self.a.disc), "hdd0": str(self.a.hdd0), "devflash": str(self.a.devflash),
                "rpcs3": str(getattr(self.a, "rpcs3", "")), "settings_source": sha(cs) if cs.is_file() else "absent"}

    def outputs(self, step):
        """(required, optional) glob patterns, relative to the install folder, of the files a finished step leaves. Each required
        pattern must match a file; every file either kind matched when the step finished is listed in its marker and must still be
        there (an antivirus or a clean-up tool can remove game/jsp.exe or the lifted sources after a build)."""
        if step == "lift":
            return ["build/recompiled/ppu_recomp.h", "build/recompiled/ppu_recomp_*.cpp"], []
        if step == "spu":
            return ["build/spu/spu_workloads.c", "build/spu/*/spu_recomp.c"], []
        if step == "build":
            return [f"build/port/{self.exe}"], []
        return ([f"game/{self.exe}", "game/EBOOT.elf", "paths.txt"],
                ["game/ex_logo_A.rgba", *(f"game/{n}" for n in PORT_MENU_ART),
                 *(f"game/{d}-*.dll" for d in FFMPEG_DLL_FAMILIES), "jsp-settings.exe"])

    def output_files(self, step):
        """The files the step's patterns match now, sorted, relative to the install folder with '/'."""
        req, opt = self.outputs(step)
        return sorted({f.relative_to(self.root).as_posix() for pat in req + opt for f in self.root.glob(pat) if f.is_file()})

    def missing_outputs(self, step, listed=None):
        """The required patterns that match no file, then the listed files (from the marker) that are gone."""
        req, _ = self.outputs(step)
        miss = [pat for pat in req if not any(f.is_file() for f in self.root.glob(pat))]
        return miss + [f for f in (listed or []) if f not in miss and not (self.root / f).is_file()]

    def marker(self, step):
        return self.build / "markers" / f"{step}.done"

    def stale_reason(self, step):
        """'' when the marker is current, else why the step has to run."""
        m = self.marker(step)
        if step in self.a.force:
            return "forced"
        if not m.is_file():
            return "no marker"
        t = m.read_text().strip()
        if not t.startswith(MARKER_TAG):
            return "old plain marker (counts as stale)"
        try:
            old = json.loads(t[len(MARKER_TAG):])
        except ValueError:
            return "unreadable marker"
        listed = old.pop(OUTPUTS_KEY, None)   # absent in a marker written before outputs were listed: the required patterns still count
        new = self.inputs(step)
        diff = sorted(k for k in set(old) | set(new) if old.get(k) != new.get(k))
        if diff:
            return "input changed: " + ", ".join(diff)
        miss = self.missing_outputs(step, listed if isinstance(listed, list) else None)
        if miss:
            return "output missing: " + ", ".join(miss[:5]) + (f" and {len(miss) - 5} more" if len(miss) > 5 else "")
        if step == "lift":
            try:
                verify_lod_hooks(self)
            except (OSError, ValueError, KeyError, struct.error) as e:
                return "LOD output verification failed: " + str(e)
        return ""

    def mark(self, step):
        self.marker(step).parent.mkdir(parents=True, exist_ok=True)
        self.marker(step).write_text(MARKER_TAG + json.dumps({**self.inputs(step), OUTPUTS_KEY: self.output_files(step)}, sort_keys=True) + "\n")


def reset_if_moved(c):
    """The compile tree (CMake cache, ninja files) holds absolute paths: when the install folder is not the one the tree was made in
    (folder renamed or moved), drop the compile tree and the build/place markers; lift and SPU output holds no paths and stays."""
    f = c.build / "root.txt"
    now = str(c.root.resolve())
    old = f.read_text().strip() if f.is_file() else ""
    if old and old.lower() != now.lower():
        say(f"WARN R1 install folder moved from {old} to {now}: compile tree reset")
        shutil.rmtree(c.build / "port", ignore_errors=True)
        for s_ in ("build", "place"):
            c.marker(s_).unlink(missing_ok=True)
    c.build.mkdir(parents=True, exist_ok=True)
    f.write_text(now + "\n")


def run(name, cmd, logfile, cwd=None, env=None):
    """Run one command, write its output to logfile, return (ok, seconds)."""
    t0 = time.time()
    say(f"[{name}] start")
    pathlib.Path(logfile).parent.mkdir(parents=True, exist_ok=True)
    with open(logfile, "wb") as f:
        rc = subprocess.run(cmd if isinstance(cmd, str) else [str(c) for c in cmd], stdout=f, stderr=subprocess.STDOUT, cwd=cwd, env=env).returncode
    dt = time.time() - t0
    scrub_file(logfile)
    say(f"[{name}] {'ok' if rc == 0 else 'FAILED rc=' + str(rc)} in {dt:.0f} s (log {logfile})")
    return rc == 0, dt


def tree_size(p):
    p = pathlib.Path(p)
    return sum(f.stat().st_size for f in p.rglob("*") if f.is_file())


# ---------------------------------------------------------------- steps
def insn_patches(c):
    """The --insn-patches file of the v18 tree for the US 1.00 code, else None. Its addresses are that code's: the lifter stops when an
    instruction word differs from the patch's `orig`, so the EU build lifts without it."""
    f = c.root / "port" / INSN_PATCHES
    return f if c.region == "US" and f.is_file() else None


def lod_hook_tool(c):
    def load():
        path = c.root / "port" / "lod_hooks.py"
        spec = importlib.util.spec_from_file_location("jsp_lod_hooks", path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module
    return c.cached("lod_hook_tool", load)


def lod_hook_args(c):
    return (c.root / "port" / "lift_lod_hooks.json", c.eboot, c.region, c.tools / "ppu_lifter.py")


def lod_hook_plan(c):
    return lod_hook_tool(c).plan(*lod_hook_args(c))


def game_hooks_file(c):
    return c.root / "port" / "lift_game_hooks.json"


def merged_fn_hooks(c, an):
    """One --fn-hooks file for the lifter: the LOD manifest's hooks plus port/lift_game_hooks.json's (Impossible AI). Only used
    when the LOD plan accepts the program, so both sets follow the same program check."""
    spec = json.loads(lod_hook_args(c)[0].read_text())
    extra = json.loads(game_hooks_file(c).read_text()) if game_hooks_file(c).is_file() else {"hooks": []}
    seen = {int(e["addr"], 0) for e in spec["hooks"]}
    hooks = list(spec["hooks"]) + [e for e in extra.get("hooks", []) if int(e["addr"], 0) not in seen]
    out = an / "fn_hooks_all.json"
    out.write_text(json.dumps({"schema": 1, "hooks": hooks}, indent=1) + "\n")
    return out


def verify_lod_hooks(c):
    return lod_hook_tool(c).verify(c.build / "recompiled", *lod_hook_args(c))


def step_lift(c):
    """@ docs/notes/SETUP.md of this repository: ppu_loader.py, then ppu_lifter.py with --code-end (about 25 s on the
    maintainer's PC). -X utf8: the tools open files without an encoding (Windows would write the generated C in the code page)."""
    an, out = c.build / "analysis", c.build / "recompiled"
    an.mkdir(parents=True, exist_ok=True)
    out.mkdir(parents=True, exist_ok=True)
    hook_tool = lod_hook_tool(c)
    (out / hook_tool.RECEIPT).unlink(missing_ok=True)
    e = str(c.eboot)
    ok, t1 = run("lift: ppu_loader", [*c.py, c.tools / "ppu_loader.py", e, "-o", str(an) + os.sep], an / "ppu_loader.log")
    if not ok:
        return False
    # the v0.19 lifter wants the function list completed by find_functions.py and the TOC value
    funcs = an / "functions.json"
    ok, t3 = run("lift: find_functions", [*c.py, c.tools / "find_functions.py", e, "--seed-json", an / "EBOOT.functions.json",
                                          "--output", funcs], an / "find_functions.log")
    if not ok:
        return False
    jobs_args = ["--toc", TOC, "-j"]   # --toc goes before the job count; the pair is spliced in front of it
    if insn_patches(c):
        jobs_args = ["--insn-patches", str(insn_patches(c)), *jobs_args]   # the Port Settings row (on unless JSP_PORT_MENU=0): the Options row count (see jsp_port_menu.cpp)
    if lod_hook_plan(c)["enabled"]:
        jobs_args = ["--fn-hooks", str(merged_fn_hooks(c, an)), *jobs_args]   # the LOD hooks and the game hooks (Impossible AI)
    ok, t2 = run("lift: ppu_lifter", [*c.py, c.tools / "ppu_lifter.py", e, "--functions", funcs,
                                      "--hle-stubs", an / "EBOOT.imports.json", "--code-end", CODE_END[c.region],
                                      "--chunks", "64", *jobs_args, str(c.a.jobs), "--output", out], out / "lift.log")
    t1 += t3
    if not ok:
        return False
    try:
        hook_tool.stamp(out, *lod_hook_args(c))
    except (OSError, ValueError, KeyError, struct.error) as ex:
        say("[lift] LOD hook verification failed: " + str(ex))
        return False
    n = len(list(out.glob("ppu_recomp_*.cpp")))
    say(f"[lift] {n} lifted files, {tree_size(out) / 1e6:.0f} MB of C++ in {out}, {t1 + t2:.0f} s")
    return n > 0 and (out / "ppu_recomp.h").is_file()


def step_spu(c):
    ok, _ = run("spu: jobs", [*c.py, c.root / "tools" / "lift_jobs.py", "--eboot", c.eboot, "--ps3recomp", c.root / "ps3recomp",
                              "--out", c.build / "spu", "-j", str(min(4, c.a.jobs))], c.build / "spu.log")
    n = len(list((c.build / "spu").glob("*/spu_recomp.c")))
    say(f"[spu] {n} lifted job images")
    return ok and n > 0 and (c.build / "spu" / "spu_workloads.c").is_file()


def avail_gb():
    """Free physical memory in GB (Windows: GlobalMemoryStatusEx, Linux: MemAvailable); 0 when unknown."""
    if WIN:
        import ctypes

        class MS(ctypes.Structure):
            _fields_ = [("l", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [(n, ctypes.c_ulonglong) for n in
                                                                            ("tot", "avail", "tpf", "apf", "tv", "av", "ae")]
        m = MS()
        m.l = ctypes.sizeof(MS)
        ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m))
        return m.avail / 2 ** 30
    try:
        for line in open("/proc/meminfo"):
            if line.startswith("MemAvailable:"):
                return int(line.split()[1]) / 2 ** 20
    except OSError:
        pass
    return 0


GB_PER_JOB = 1.0   # ASSUMPTION: about 1 GB per clang job on a lifted file (the largest clang process of one Linux build was 887 MB resident)


def build_jobs(requested):
    """Parallel compiles: one per GB of free RAM, at most the CPU count (never fewer than 1)."""
    if requested:
        return requested
    cpu = os.cpu_count() or 2
    g = avail_gb()
    return max(1, min(cpu, int(g / GB_PER_JOB) if g else cpu))


def tool_path(tc):
    tc = pathlib.Path(tc)
    return os.pathsep.join([str(tc / "llvm-mingw" / "bin"), str(tc / "cmake" / "bin"), str(tc / "ninja")])


def build_plan(c, jobs):
    """-> (env, configure command, build command) of the bundled-toolchain build. Paths use forward slashes (CMake)."""
    tc = pathlib.Path(c.a.toolchain)
    fw = lambda p: str(p).replace("\\", "/")
    py = c.a.python or sys.executable
    paths = toolchain_paths(tc)
    env = dict(os.environ)
    env["PATH"] = tool_path(tc) + os.pathsep + env.get("PATH", "")
    b = c.build / "port"
    cfg = [paths["T2 cmake"], "-S", c.root / "port", "-B", b, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
           "-DCMAKE_TOOLCHAIN_FILE=" + fw(c.root / "cmake" / "llvm-mingw.cmake"), "-DLLVM_MINGW_ROOT=" + fw(tc / "llvm-mingw"),
           "-DCMAKE_MAKE_PROGRAM=" + fw(paths["T3 ninja"]), "-DPS3RECOMP_DIR=" + fw(c.root / "ps3recomp"),
           "-DRECOMP_DIR=" + fw(c.build / "recompiled"), "-DSPU_DIR=" + fw(c.build / "spu"),
           "-DJSP_EBOOT=" + fw(c.eboot), "-DJSP_GAME_REGION=" + c.region,
           "-DCMAKE_C_FLAGS_RELEASE=-O2 -DNDEBUG", "-DCMAKE_CXX_FLAGS_RELEASE=-O2 -DNDEBUG", "-DPython3_EXECUTABLE=" + fw(py)]
    inc = ffmpeg_include(c.root)
    if inc:   # the opening movie: FFmpeg loaded at run time (DLLs from RPCS3, copied by the place step)
        cfg += ["-DPS3RECOMP_FFMPEG_RUNTIME=ON", "-DPS3RECOMP_FFMPEG_INCLUDE_DIR=" + fw(inc)]
    bld = [paths["T2 cmake"], "--build", b, "-j", str(jobs)]
    return env, [str(x) for x in cfg], [str(x) for x in bld]


def write_build_cmd(c, jobs):
    """build/build-port.cmd: the same two commands for a manual rebuild."""
    env, cfg, bld = build_plan(c, jobs)
    q = lambda cmd: " ".join('"' + x + '"' if " " in x else x for x in cmd)
    text = (f"@echo off\nrem Generated by firstrun.py: the build with the bundled llvm-mingw, CMake and Ninja.\n"
            f'set PATH={tool_path(c.a.toolchain)};%PATH%\n'
            f'if not exist "{c.build / "port" / "build.ninja"}" (\n    {q(cfg)} || exit /b 1\n)\n{q(bld)}\n')
    f = c.build / "build-port.cmd"
    # UTF-8 on purpose with chcp 65001: a user name with an accent (a profile folder named after the user) is in these paths and cmd reads a .cmd in the console code page
    f.write_bytes(text.replace("\n", "\r\n").encode("utf-8"))
    return f


def cmd_run_line(script):
    """cmd.exe /c with the script path quoted so that spaces and ( ) survive (with /s the outer pair of quotes is stripped)."""
    return f'cmd.exe /d /s /c ""{script}""'


def cache_home(build_dir):
    """CMAKE_HOME_DIRECTORY of an earlier configure in build_dir, '' when there is none."""
    f = pathlib.Path(build_dir) / "CMakeCache.txt"
    if f.is_file():
        for line in f.read_text(errors="replace").splitlines():
            if line.startswith("CMAKE_HOME_DIRECTORY:"):
                return line.split("=", 1)[1].strip()
    return ""


def drop_stale_cache(c):
    """The install folder was moved or renamed: CMake and Ninja refuse a cache (and re-run against the old -S/-B) made for
    another folder, so it is dropped and configured again. The lifted sources and SPU jobs are kept (they hold no path).
    Returns True when it dropped one."""
    b = c.build / "port"
    home = cache_home(b)
    if home and norm(home) != norm(c.root / "port"):
        say(f"[build] the CMake cache was made for {home}, this folder is {c.root}: configuring again")
        shutil.rmtree(b, ignore_errors=True)
        return True
    return False


def step_build(c):
    drop_stale_cache(c)
    jobs = build_jobs(c.a.jobs_build)
    write_build_cmd(c, jobs)
    env, cfg, bld = build_plan(c, jobs)
    b = c.build / "port"
    say(f"[build] {jobs} parallel compiles ({avail_gb():.1f} GB RAM free, about {GB_PER_JOB:g} GB each); the first build takes a long time "
        "(the maintainer measured 393 s with the earlier compiler on a fast PC)")
    if not (b / "build.ninja").is_file():
        ok, _ = run("build: cmake configure", cfg, c.build / "configure.log", env=env)
        if not ok:
            return False
    ok, _ = run("build: ninja", bld, c.build / "build.log", env=env)
    return ok and (b / c.exe).is_file()


def vfs_root(disc):
    """PS3_VFS_ROOT value: forward slashes and exactly one trailing '/'. A drive root ('E:\\', 'E:/', 'E:') gives 'E:/' (not
    'E://'); a folder ('D:\\Games\\BLUS31519\\', 'D:/Games/BLUS31519') gives 'D:/Games/BLUS31519/'."""
    d = str(disc).replace("\\", "/").rstrip("/")
    return d + "/"


def step_place(c):
    game = c.root / "game"
    (game / "run").mkdir(parents=True, exist_ok=True)
    exe = c.exe
    shutil.copy2(c.build / "port" / exe, game / exe)
    shutil.copy2(c.eboot, game / "EBOOT.elf")   # the player's own decrypted file, copied into the player's own install
    if (c.root / "ex_logo_A.rgba").is_file():   # the "EX" in the title logo (toolkit patch 0006; JSP_EX_LOGO=0 turns it off)
        shutil.copy2(c.root / "ex_logo_A.rgba", game / "ex_logo_A.rgba")
    for n in PORT_MENU_ART:   # the in-game Port Settings page (on unless JSP_PORT_MENU=0; toolkit patches 2516-2518) reads these next to the exe
        if (c.root / n).is_file():
            shutil.copy2(c.root / n, game / n)
    inc = ffmpeg_include(c.root)
    if inc and getattr(c.a, "rpcs3", ""):   # FFmpeg DLLs from the player's RPCS3, beside the exe (Windows looks there first); see check_movie
        src = pathlib.Path(c.a.rpcs3)
        names = ffmpeg_dll_names(inc) + sorted(x.name for x in src.glob("swresample-*.dll"))
        got = [n for n in names if (src / n).is_file()]
        for n in got:
            shutil.copy2(src / n, game / n)
        say(f"[place] movie decoder: {', '.join(got) or 'none'} copied from the RPCS3 folder")
    a = c.a
    disc = pack_path(vfs_root(disc_root(a.disc)), c.root)
    hd = lambda p: pack_path(str(pathlib.Path(p)).replace(chr(92), "/"), c.root)
    pathlib.Path(a.devflash).mkdir(parents=True, exist_ok=True)   # main() set it; see there
    lines = [f"PS3_VFS_ROOT={disc}", f"PS3_HDD0_ROOT={hd(a.hdd0)}", f"PS3_DEV_FLASH={hd(a.devflash)}",
             f"PS3_TITLE={PROFILE['game_title_env']}", "PS3_VERBOSE=0", f"EXE={exe}", "ELF=EBOOT.elf"]
    pathlib.Path(a.hdd0).mkdir(parents=True, exist_ok=True)   # relative to the folder if inside; see unpack_path
    (c.root / "paths.txt").write_text("\n".join(lines) + "\n")
    say(f"[place] {game / exe} ({(game / exe).stat().st_size / 1e6:.0f} MB), paths.txt for the launcher")
    build_settings_window(c.root)
    return True


# ---------------------------------------------------------------- online service (ENHANCEMENT; FIX (review): offline unless a service is selected)
# A fresh install is offline: this repository names no online server and no Discord application, and setup chooses none. Online starts when the
# player selects a service: in the settings window's Online tab (re-psn with a server they type or find on the LAN, or a community preset), or on
# the game's Port Settings > Online page. Settings already present are never changed (an upgrade keeps what the player had).
# A package may ship one service as <install folder>\online-service.ini (SERVICE_FILE; assemble_payload.py --online-service). Nothing in this
# repository ships one; a build that does says so in its own notes (a test build says it is one: [service] test_build=1).
#     [service]  label=<shown in the log and the Online tab>   test_build=0|1
#     [repsn]    server=host[:port]   rollback=0|1 (1)   relay=0|1 (1)
#     [discord]  app_id=<the Discord application's numeric id>   (Rich Presence is off without one: jsp_discord.cpp)
# FIX (offer only): the file only OFFERS the service. The first run writes nothing for it (no repsn.ini, no JSP_ROLLBACK or JSP_ROLLBACK_RELAY line,
# no JSP_DISCORD_APP_ID) and only logs the offer and the one step that turns it on: the settings window's Online tab, button "Use <label>"
# (" (TEST BUILD)" added for a test build; service_button). That click (launcher/JStarsLauncher.cs UseService, the same in JStarsLauncher19.cs)
# writes what this step wrote before, only where nothing is set: the shared repsn.ini (re-psn on, that server, an online name) when no repsn.ini or
# community.ini exists in the shared folder and the game has no repsn.ini of its own; then, unless the settings file has a JSP_ROLLBACK line or a
# rollback role key, JSP_ROLLBACK=1 (the lobby start: the game's own Online Battle room pairs the players and rollback runs the fight;
# jsp_net_online.h NC_NATIVE) and JSP_ROLLBACK_RELAY; and app_id as JSP_DISCORD_APP_ID unless the settings file has a JSP_DISCORD_APP_ID or
# JSP_DISCORD_SERVICE line or JSP_DISCORD=0 (test14's dormant JSP_DISCORD=1 is no choice: DiscordChoiceKept). JSP_ROLLBACK is a settings line, not a game-side default: the thread registry reads it at process attach
# (jsp_thread_registry.cpp), before any code of the game runs. On an EU disc the game itself refuses the rollback takeover (US 1.00 addresses,
# jsp_net_native_fight.cpp) and Online Battle plays on its own netcode. Off switch for the log lines: --no-online-defaults or JSP_ONLINE_DEFAULTS=0.
SERVICE_FILE = "online-service.ini"
ONLINE_ROLE_KEYS = ("JSP_ROLLBACK_LISTEN", "JSP_ROLLBACK_JOIN", "JSP_ROLLBACK_VIA", "JSP_ROLLBACK_BENCH")
_SERVICE_HOST = re.compile(r"[A-Za-z0-9](?:[A-Za-z0-9.-]{0,251}[A-Za-z0-9])?(?::(\d{1,5}))?")


def read_service(root):
    """The service this install was packaged with: (None, None) without SERVICE_FILE, (dict, None) when it is valid, (None, reason) when it
    is not (then nothing is selected). Untrusted input: 64 KB at most, only the keys above, nothing executed."""
    p = pathlib.Path(root) / SERVICE_FILE
    if not p.is_file():
        return None, None
    try:
        raw = p.read_bytes()
    except OSError as e:
        return None, f"could not be read ({e.__class__.__name__})"
    if len(raw) > 64 * 1024:
        return None, "is over 64 KB"
    sec, vals = None, {}
    for line in raw.decode("utf-8-sig", "replace").splitlines():
        line = line.strip()
        if not line or line[0] in "#;":
            continue
        if line.startswith("[") and line.endswith("]"):
            sec = line[1:-1].strip().lower()
        elif "=" in line and sec:
            k, v = line.split("=", 1)
            vals[(sec, k.strip().lower())] = v.strip()
    label, server, app = vals.get(("service", "label"), ""), vals.get(("repsn", "server"), ""), vals.get(("discord", "app_id"), "")
    if not (1 <= len(label) <= 64) or not all(" " <= c <= "~" for c in label):
        return None, "has no valid [service] label= (1 to 64 printable ASCII characters)"
    m = _SERVICE_HOST.fullmatch(server)
    if not m or (m.group(1) and not 1 <= int(m.group(1)) <= 65535):
        return None, "has no valid [repsn] server= (host or host:port, port 1 to 65535)"
    if app and not (app.isascii() and app.isdigit() and len(app) <= 20):
        return None, "has an invalid [discord] app_id= (the application's numeric id)"
    return {"label": label, "server": server, "app_id": app, "test": vals.get(("service", "test_build"), "0") == "1",
            "rollback": vals.get(("repsn", "rollback"), "1") != "0", "relay": vals.get(("repsn", "relay"), "1") != "0"}, None


def shared_dir(root, portable, env=None):
    """The folder of repsn.ini / community.ini, as jsp_online.cpp resolve_dirs and the settings window find it; None without APPDATA."""
    env = os.environ if env is None else env
    if env.get("PS3RECOMP_SHARED_DIR"):
        return pathlib.Path(env["PS3RECOMP_SHARED_DIR"])
    if portable:
        return pathlib.Path(root) / "shared"
    ad = env.get("APPDATA")
    return pathlib.Path(ad) / "PS3Recomp" if ad else None


def settings_file(root, portable, env=None):
    """The play_settings.txt jsp-launcher.exe reads (installer README, "Settings: which file wins", rules 2 to 4)."""
    env = os.environ if env is None else env
    root = pathlib.Path(root)
    if (root / "settings_here.txt").is_file() or (root / "play_settings.txt").is_file() or portable or not env.get("APPDATA"):
        return root / "play_settings.txt"
    return pathlib.Path(env["APPDATA"]) / APPDIR / "play_settings.txt"


# Refresh-rate matching (toolkit patch 8051). The same rule and note as RefreshMatch in launcher/JStarsLauncher.cs and
# JStarsLauncher19.cs (refresh_match_test.py checks all three): the game runs at 30 fps, so a screen rate is even when it is a multiple of
# 30 or one below one (59 = 59.94 Hz); 144 Hz shows frames for 4, 5, 5, 5, 5 refreshes (judder). REFRESH_MATCH=auto makes fullscreen
# use an even rate (rsx_refresh_pick.h); a window never changes the desktop mode.
def refresh_even(hz):
    return hz >= 30 and (hz % 30 == 0 or (hz + 1) % 30 == 0)


def refresh_note(hz):
    """The launchers' note for a screen at hz Hz, or None (even, or not known: 0 / 1 = hardware default)."""
    if not hz or hz <= 1 or refresh_even(hz):
        return None
    return f"Your screen runs at {hz} Hz. For smoother motion, use {'120 Hz or 240 Hz' if hz >= 100 else '60 Hz'}, or Fullscreen."


def primary_refresh():
    """The primary screen's current refresh rate (EnumDisplaySettingsW, ENUM_CURRENT_SETTINGS); 0 when not known or not on Windows."""
    if os.name != "nt":
        return 0
    import ctypes
    import struct
    dm = ctypes.create_string_buffer(220)                 # DEVMODEW
    struct.pack_into("<H", dm, 68, 220)                    # dmSize
    try:
        if not ctypes.windll.user32.EnumDisplaySettingsW(None, -1, dm):
            return 0
    except (AttributeError, OSError):
        return 0
    return struct.unpack_from("<I", dm, 184)[0]           # dmDisplayFrequency


def service_button(svc):
    """The text of the settings window's button that turns the offered service on (ServiceButtonText in the launchers)."""
    return f"Use {svc['label']}" + (" (TEST BUILD)" if svc["test"] else "")


def online_defaults(root, portable, env=None, region=None):
    """FIX (offer only): logs the online service a package offers, if any (see above). Writes nothing: the player turns the service on with one
    click in the settings window's Online tab. Returns the log lines. region: the disc's region ("US", "EU"); None = not known."""
    env = os.environ if env is None else env
    if env.get("JSP_ONLINE_DEFAULTS", "1") == "0":
        return ["[online] defaults: skipped (JSP_ONLINE_DEFAULTS=0)"]
    svc, bad = read_service(root)
    if bad:
        return [f"[online] {SERVICE_FILE} {bad}: no online service offered, online stays off"]
    if svc is None:
        return ["[online] no online service selected: online stays off. To play Online Battle, choose a server in the settings window's "
                "Online tab (or the game's Options > Port Settings > Online)"]
    tag = "[online] TEST BUILD: " if svc["test"] else "[online] "
    out = [f"{tag}this build offers the online service \"{svc['label']}\" ({SERVICE_FILE}). Nothing is set up yet, online stays off until you "
           f"turn it on: settings window, Online tab, click \"{service_button(svc)}\" (one click)"]
    sd = shared_dir(root, portable, env)
    gd = pathlib.Path(root) / "game" if portable else (pathlib.Path(env["APPDATA"]) / APPDIR if env.get("APPDATA") else None)
    present = [p for p in (sd / "repsn.ini", sd / "community.ini", gd and gd / "repsn.ini") if p and p.exists()] if sd else []
    if present:
        out.append("[online] online settings already present (" + ", ".join(p.name for p in present) + "): kept; the click keeps them too")
    if region not in (None, "US") and svc["rollback"]:
        out.append(f"[online] the rollback takeover is US-disc only: on this {region} disc Online Battle uses the game's own netcode")
    return out


SETTINGS_HASH = "jsp-settings.exe.src-sha256"   # beside the exe: SHA-256 of the tools/jsp-settings.cs it was built from


def settings_window_stale(root):
    """True when jsp-settings.exe is missing, or was not built from the tools/jsp-settings.cs that is there now. The source's hash
    is kept in a file beside the exe (file dates change with every copy and unzip, so they say nothing). An exe without that file,
    like the one setup builds, counts as stale once and is rebuilt on the next run."""
    src, out, mark = root / "tools" / "jsp-settings.cs", root / "jsp-settings.exe", root / SETTINGS_HASH
    if not out.is_file():
        return True
    try:
        return mark.read_text().strip() != hashlib.sha256(src.read_bytes()).hexdigest()
    except OSError:
        return True


def build_settings_window(root):
    """jsp-settings.exe (the settings window, tools/jsp-settings.cs) with the C# compiler that comes with Windows (.NET Framework 4),
    when it is not there yet or is older than the source (an update in place brings a new tools/jsp-settings.cs, and the old window
    must not stay): setup builds it while copying files; the portable zip gets it here. Never fails the step. The new exe is built
    beside the old one and replaces it only when it compiled, so a failed build or a window that is still open keeps the old one."""
    src, out = root / "tools" / "jsp-settings.cs", root / "jsp-settings.exe"
    if not src.is_file() or os.name != "nt" or not settings_window_stale(root):
        return
    win = os.environ.get("WINDIR", r"C:\Windows")
    csc = next((p for p in (pathlib.Path(win) / "Microsoft.NET" / f / "v4.0.30319" / "csc.exe" for f in ("Framework64", "Framework"))
                if p.is_file()), None)
    if not csc:
        say("[place] settings window: no C# compiler of Windows found; start the game with jsp-launcher.exe")
        return
    tmp = root / "jsp-settings.exe.new"
    cmd = [str(csc), "/nologo", "/target:winexe", "/optimize+", "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll",
           f"/out:{tmp}", str(src)]
    if (root / "jsp-launcher.ico").is_file():
        cmd.insert(4, f"/win32icon:{root / 'jsp-launcher.ico'}")
    had = out.is_file()
    r = subprocess.run(cmd, capture_output=True, text=True)
    done = False
    if tmp.is_file():
        try:
            os.replace(tmp, out)
            (root / SETTINGS_HASH).write_text(hashlib.sha256(src.read_bytes()).hexdigest() + "\n")
            done = True
        except OSError as e:
            say(f"[place] settings window: the new build could not replace jsp-settings.exe ({e.strerror or type(e).__name__}); close the window and run this step again")
        finally:
            tmp.unlink(missing_ok=True)
    say(f"[place] settings window: {'jsp-settings.exe ' + ('rebuilt' if had else 'built') if done else ('kept the old jsp-settings.exe' if had else 'not built') + ' (csc exit ' + str(r.returncode) + ')'}")


# First-launch resolution (graphics lane 2). The same numbers as AutoRes in launcher/JStarsLauncher.cs and JStarsLauncher19.cs
# (autores_test.py checks both): RES_SCALE n renders n x 1280x720 and the image is stretched to the window, so the scale is picked
# from the primary screen's current mode as a 16:9 height (the shorter of height and width x 9/16): at least 2000 -> 3, at least
# 1000 -> 2, else 1; capped by the largest dedicated video memory of the display adapters: under 1536 MB -> 1, under 3584 MB -> 2,
# not readable -> 2. 4 is never picked.
AUTORES_STEPS = ((2000, 3), (1000, 2))       # (16:9 height at least, RES_SCALE), else 1
AUTORES_VRAM_CAPS = ((1536, 1), (3584, 2))   # (dedicated video memory under MB, highest RES_SCALE)
AUTORES_UNKNOWN_CAP = 2


def autores_for(w, h, vram_mb):
    """RES_SCALE for a w x h screen and vram_mb MB of dedicated video memory (0 or None = not readable)."""
    if w < h:
        w, h = h, w
    eff = min(h, w * 9 // 16)
    scale = next((s for least, s in AUTORES_STEPS if eff >= least), 1)
    cap = AUTORES_UNKNOWN_CAP if not vram_mb else next((c for under, c in AUTORES_VRAM_CAPS if vram_mb < under), 4)
    return max(1, min(scale, cap))


def primary_screen():
    """The primary screen's current mode in real pixels (EnumDisplaySettingsW, ENUM_CURRENT_SETTINGS); None when not on Windows."""
    if os.name != "nt":
        return None
    import ctypes
    dm = ctypes.create_string_buffer(220)                 # DEVMODEW
    struct.pack_into("<H", dm, 68, 220)                    # dmSize
    try:
        if not ctypes.windll.user32.EnumDisplaySettingsW(None, -1, dm):
            return None
    except (AttributeError, OSError):
        return None
    w, h = struct.unpack_from("<II", dm, 172)              # dmPelsWidth, dmPelsHeight
    return (w, h) if w and h else None


def dedicated_vram_mb():
    """The largest dedicated video memory any display adapter reports in the registry, in MB; 0 = not readable."""
    if os.name != "nt":
        return 0
    import winreg
    best = 0
    try:
        cls = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}")
    except OSError:
        return 0
    with cls:
        i = 0
        while True:
            try:
                sub = winreg.EnumKey(cls, i)
            except OSError:
                break
            i += 1
            if len(sub) != 4:
                continue
            try:
                with winreg.OpenKey(cls, sub) as k:
                    size = 0
                    for name in ("HardwareInformation.qwMemorySize", "HardwareInformation.MemorySize"):
                        try:
                            v, _t = winreg.QueryValueEx(k, name)
                        except OSError:
                            continue
                        size = int.from_bytes(v[:8], "little") if isinstance(v, bytes) else int(v)   # REG_QWORD / REG_DWORD, or REG_BINARY
                        break
                    best = max(best, size >> 20)
            except OSError:
                continue
    return best


def display_defaults(root, portable, env=None, screen=None, vram_mb=None):
    """FIX (first launch only): writes RES_SCALE for this PC's screen into the settings file jsp-launcher.exe reads, when that file has
    no RES_SCALE line (a player who never chose; most start through jsp-launcher.exe and never open the settings window). A file
    with a RES_SCALE line, whatever its value, is never changed. JSP_AUTORES=0 skips it. screen / vram_mb: for tests (None = detect).
    RES_SCALE_AUTO=1 marks the value as automatic: the game's safe mode (jsp_safemode.h) may step it down; a choice drops the mark.
    Returns the log lines."""
    env = os.environ if env is None else env
    if env.get("JSP_AUTORES", "1") == "0":
        return ["[display] first-launch resolution: skipped (JSP_AUTORES=0)"]
    f = settings_file(root, portable, env)
    try:
        text = f.read_text(encoding="utf-8-sig", errors="replace") if f.is_file() else ""
    except OSError as e:
        return [f"[display] first-launch resolution: {f} not readable ({e.strerror or type(e).__name__}); nothing written"]
    if any(re.match(r"RES_SCALE\s*=", line.strip()) for line in text.splitlines() if not line.lstrip().startswith(("#", ";"))):
        return [f"[display] resolution: kept the RES_SCALE line of {f}"]
    scr = screen if screen is not None else primary_screen()
    if not scr:
        return ["[display] first-launch resolution: screen size not known; the game starts at 720p (RES_SCALE 1)"]
    vram = dedicated_vram_mb() if vram_mb is None else vram_mb
    scale = autores_for(scr[0], scr[1], vram)
    note = (f"# First run: RES_SCALE picked for this PC (screen {scr[0]}x{scr[1]}, "
            f"{str(vram) + ' MB video memory' if vram else 'video memory not known'}); change it in the settings window, Display tab")
    try:
        f.parent.mkdir(parents=True, exist_ok=True)
        with open(f, "a", encoding="utf-8", newline="\r\n") as h:
            h.write(("\n" if text and not text.endswith("\n") else "") + note + "\n" + f"RES_SCALE={scale}\nRES_SCALE_AUTO=1\n")
    except OSError as e:
        return [f"[display] first-launch resolution: could not write {f} ({e.strerror or type(e).__name__}); the game starts at 720p"]
    label = {1: "720p", 2: "1440p", 3: "4K"}[scale]
    return [f"[display] first-launch resolution: RES_SCALE={scale} ({label} internal) for the "
            f"{scr[0]}x{scr[1]} screen, written to {f}"]


def ask_valid(ask, out, title, saved, check, hint):
    """Ask until check(answer) returns no failed line. '' keeps the saved answer, q quits. None = quit or input ended."""
    cur = saved
    while True:
        try:
            ans = ask(f"{title}" + (f" [{cur}]" if cur else "") + ": ").strip().strip('"')
        except EOFError:
            print("(input ended)", file=out)
            return None
        if ans.lower() == "q":
            return None
        ans = ans or cur
        bad = [m for lvl, _cid, m in check(ans) if lvl == "FAIL"] if ans else [hint]
        if not bad:
            return ans
        for m in bad:
            print("  " + m, file=out)


def interactive(a, root, ask=input, out=None):
    """The portable zip's text UI: fills a.disc and a.eboot from questions (same checks as the installer's pages),
    keeps them in jsp-install.ini. Returns False when the player quit (q) or input ended."""
    out = out or sys.stdout
    cp = read_ini(root)
    if not cp.has_section("install"):
        cp.add_section("install")
    saved = {k: unpack_path(ini_get(cp, k), root) for k in ("disc", "eboot")}
    print("\nJ-Stars Victory VS-EX: Fan Revival: first run (portable)", file=out)
    print("Nothing of the game is included or downloaded. This builds the port on your PC from your own copy of the game.\n"
          "Everything stays in this folder: " + str(root) + "\nType q at any question to stop; start again later and finished steps are kept.\n",
          file=out)
    d = ask_valid(ask, out, "Folder of your game disc (the one that holds PS3_GAME)", saved["disc"],
                  lambda x: check_disc(x)[0], "Type the folder of your game disc.")
    if d is None:
        return False
    e = ask_valid(ask, out, "Your decrypted EBOOT.elf, from your own copy (see RPCS3 and its documentation)", saved["eboot"],
                  lambda x: check_eboot(x, d, check_disc(d)[1], a.allow_unknown_eboot), "Type the path of your decrypted EBOOT.elf.")
    if e is None:
        return False
    a.disc, a.eboot = str(disc_root(d)), e
    if ffmpeg_include(root) and not a.rpcs3:   # optional: the opening movie needs RPCS3's FFmpeg DLLs (see check_movie)
        cur = unpack_path(ini_get(cp, "rpcs3"), root)
        while True:
            try:
                ans = ask("RPCS3 folder, for the opening movie (Enter " + ("keeps it" if cur else "skips it: the movie stays black") + ")" +
                          (f" [{cur}]" if cur else "") + ": ").strip().strip('"')
            except EOFError:
                ans = ""
            if ans.lower() == "q":
                return False
            ans = ans or cur
            if not ans:
                break
            lvl, _cid, msg = check_movie(root, ans)[0]
            if lvl == "OK":
                cur = ans
                break
            print("  " + msg, file=out)
        a.rpcs3 = cur
        cp.set("install", "rpcs3", pack_path(cur, root) if cur else "")
    for k, v in (("disc", a.disc), ("title_id", check_disc(a.disc)[1]), ("eboot", a.eboot)):
        cp.set("install", k, pack_path(v, root) if k != "title_id" else v)
    cp.set("install", "portable", "1" if a.portable else ini_get(cp, "portable", "0"))
    write_ini(root, cp)
    return True


def main(argv=None, ask=input):
    global _log
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", help="the install folder (default: the folder of this script)")
    ap.add_argument("--disc")
    ap.add_argument("--eboot")
    ap.add_argument("--devflash", default="", help="the dev_flash folder of an RPCS3 install (read only at run time)")
    ap.add_argument("--rpcs3", default="", help="RPCS3 folder: its FFmpeg DLLs are copied beside the game for the opening movie (optional)")
    ap.add_argument("--hdd0", default="", help="folder for the game's saves and installed data (default: the data folder)")
    ap.add_argument("--log", help="append the log to this file")
    ap.add_argument("--logdir", help=f"write a new firstrun-<time>.log in this folder and keep the newest {LOGS_KEPT}")
    ap.add_argument("--until", default="all", choices=["checks", "lift", "spu", "build", "all"])
    ap.add_argument("--toolchain", help="folder with llvm-mingw/, cmake/bin, ninja/ (default: toolchain next to this script)")
    ap.add_argument("--python", help="python.exe CMake uses for the HLE table (default: this one)")
    ap.add_argument("--jobs", type=int, default=0, help="parallel workers (default: by CPUs and RAM)")
    ap.add_argument("--force", action="append", default=[], help="redo this step even if its marker is current")
    ap.add_argument("--interactive", action="store_true", help="the portable zip's text UI: ask for the inputs, keep the answers")
    ap.add_argument("--answers", help="with --interactive: read the answers from this file, one per line (scripted test runs; "
                                      "an empty line keeps the saved answer)")
    ap.add_argument("--allow-unknown-eboot", action="store_true", help="opt in: go on with an EBOOT.elf this port does not know (check E3 "
                    "becomes a WARN, the build is unsupported); the other region's known EBOOT is still refused")
    ap.add_argument("--portable", action="store_true", help="saves and settings in the install folder (jsp-install.ini portable=1)")
    ap.add_argument("--no-online-defaults", action="store_true", help="do not log the online service this build offers in " + SERVICE_FILE +
                    " (none in this repository). The first run never turns it on: the settings window's Online tab does, on the player's click")
    a = ap.parse_args(argv)
    a.root = os.path.abspath(a.root or str(pathlib.Path(__file__).resolve().parent))   # CMake is run from other folders: absolute paths only
    root = pathlib.Path(a.root)
    if not a.interactive and not (a.disc and a.eboot):
        ap.error("--disc and --eboot are required (or --interactive)")
    a.portable = is_portable(root, a.portable)
    if a.answers:
        lines = iter(pathlib.Path(a.answers).read_text(encoding="utf-8-sig").splitlines())

        def ask(prompt="", _it=lines):
            try:
                ans = next(_it)
            except StopIteration:
                raise EOFError
            print(f"{prompt}{ans}")
            return ans
    logfile = a.log or (open_logdir(a.logdir) if a.logdir else (str(root / "logs" / "firstrun.log") if a.interactive else None))
    if logfile:
        pathlib.Path(logfile).parent.mkdir(parents=True, exist_ok=True)
        _log = open(logfile, "a", encoding="utf-8")
    a.toolchain = os.path.abspath(a.toolchain or str(root / "toolchain"))
    a.jobs_build = a.jobs                      # 0 = decide from the free RAM when the build starts
    a.jobs = a.jobs or max(1, min(os.cpu_count() or 1, 4))
    say(f"== firstrun {time.strftime('%Y-%m-%d %H:%M:%S')} until={a.until} root={a.root} portable={int(a.portable)}")
    if a.interactive and not interactive(a, root, ask):
        say("RESULT: stopped, nothing was changed beyond the answers saved so far")
        return 3
    a.hdd0 = a.hdd0 or str(data_dir(root, a.portable) / "hdd0")
    loc = root / "build" / "location.txt"
    if loc.is_file() and norm(loc.read_text().strip()) != norm(root):
        say(f"the folder was moved or renamed (was {loc.read_text().strip()}); paths inside it are re-derived")
    loc.parent.mkdir(parents=True, exist_ok=True)
    loc.write_text(str(root) + "\n")
    checks = check_paths(a.root, a.disc)
    disc_checks, tid = check_disc(a.disc) if not path_problems(a.disc, "disc folder") else ([], "")
    checks += disc_checks + check_eboot(a.eboot, a.disc, tid, a.allow_unknown_eboot) + check_space(a.root)
    if a.until in ("build", "all"):
        checks += check_toolchain(a.toolchain)
    if a.until == "all" and a.devflash:
        checks.append(check_flash(a.devflash))
    if a.until == "all":
        checks += check_movie(a.root, a.rpcs3)
    for lvl, cid, msg in checks:
        say(f"{lvl:<4} {cid} {msg}")
    if any(lvl == "FAIL" for lvl, _, _ in checks):
        say("RESULT: failed, see the FAIL lines above")
        return 1
    if a.until == "checks":
        say("RESULT: ok, inputs accepted")
        return 0
    # No dev_flash given (the usual case): an empty folder of the install's own, so the runtime never falls back to a
    # dev_flash path of its own. Set after the checks (F1 only checks a folder that was given).
    a.devflash = a.devflash or str(root / "dev_flash")
    c = Ctx(a, TITLE_IDS[tid], tid)
    reset_if_moved(c)
    last = STEPS.index("place" if a.until == "all" else a.until)
    fns = {"lift": step_lift, "spu": step_spu, "build": step_build, "place": step_place}
    for s in STEPS[1:last + 1]:
        why = c.stale_reason(s)
        if not why:
            say(f"[{s}] already done (inputs unchanged), skipped")
            continue
        say(f"[{s}] running: {why}")
        if s == "build" and why.startswith("input changed") and any(k in why for k in ("toolchain", "ffmpeg", "port_sources", "toolkit")):
            # toolchain, ffmpeg: the CMake cache names the old ones. port_sources, toolkit: a new version's files can be older than
            # the objects the last build left (the portable zip dates every file 1980-01-01), so ninja would keep the old code.
            shutil.rmtree(c.build / "port", ignore_errors=True)
        if not fns[s](c):
            say(f"RESULT: failed, step {s} stopped; see {c.build}")
            return 1
        miss = c.missing_outputs(s)   # a step that reports success without its files would otherwise run again on every start
        if miss:
            say(f"[{s}] finished without {', '.join(miss)}")
            say(f"RESULT: failed, step {s} stopped; see {c.build}")
            return 1
        c.mark(s)
    if a.until == "all" and not a.no_online_defaults:
        for line in online_defaults(root, a.portable, region=c.region):
            say(line)
    if a.until == "all":   # first launch only: RES_SCALE for this screen when the settings file has no RES_SCALE line
        for line in display_defaults(root, a.portable):
            say(line)
    say(f"RESULT: ok, steps up to {STEPS[last]} done")
    if a.until == "all":
        if (c.root / "jsp-settings.exe").is_file():
            say("Start the game with jsp-settings.exe in this folder (settings: resolution, window, controls, Online; then Start Game), "
                "or directly with jsp-launcher.exe. The first start installs the game data from your disc.")
        else:   # no C# compiler of Windows: build_settings_window said so above
            say("Start the game with jsp-launcher.exe in this folder (the settings window could not be built, see above). "
                "The first start installs the game data from your disc.")
        svc = read_service(root)[0]
        if svc:   # FIX (offer only): the service is offered; nothing is on until the player clicks
            say(f"Online is off until you turn it on: this build offers \"{svc['label']}\"" + (" (TEST BUILD)" if svc["test"] else "") +
                f". Settings window, Online tab, click \"{service_button(svc)}\" (one click). Then: Main Menu > Battle Modes > Online Battle > "
                "Friendly Match (2 vs 2); one player picks Create a Room, the other Search for a Room.")
        else:   # FIX (review): offline until the player selects a service
            say("Online is off until you choose an online server: settings window, Online tab (or in the game: Options > Port Settings > Online).")
        note = refresh_note(primary_refresh())   # 8051: the screen's rate is uneven for 30 fps (the launchers show the same note)
        if note:
            say(f"[display] {note} (Display tab: Fullscreen (smoothest))")
    return 0


if __name__ == "__main__":
    sys.exit(main())
