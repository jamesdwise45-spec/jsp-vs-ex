#!/usr/bin/env python3
"""Checks the first-launch resolution (RES_SCALE picked for the screen when the player never chose one).

    python autores_test.py [REPO_ROOT]

1. Both launchers (JStarsLauncher.cs, JStarsLauncher19.cs) carry the same AutoRes block, its tables hold firstrun.py's numbers
   (AUTORES_STEPS, AUTORES_VRAM_CAPS, AUTORES_UNKNOWN_CAP), and LoadSettings asks AutoRes only when the file has no RES_SCALE line.
2. firstrun.autores_for on a table of screens and video memory sizes.
3. firstrun.display_defaults in a scratch folder: writes RES_SCALE when there is no line, keeps every other line, never changes a file
   that has a RES_SCALE line (any value), is idempotent, and JSP_AUTORES=0 skips it.
4. Windows only (the .NET Framework 4 csc): the C# AutoRes.ForScreen compiled on its own gives the same answers as autores_for.
Standard library only.
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile

root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2])
sys.path.insert(0, str(root / "installer" / "tools"))
import firstrun  # noqa: E402

fails = []


def check(name, ok):
    print(("ok   " if ok else "FAIL ") + name)
    if not ok:
        fails.append(name)


def block(text):
    a = text.find("    // ---- AutoRes:")
    b = text.find("    // ---- end AutoRes")
    return text[a:b].replace("\r\n", "\n") if a >= 0 and b > a else None


c1 = (root / "launcher/JStarsLauncher.cs").read_text(encoding="utf-8")
c2 = (root / "launcher/JStarsLauncher19.cs").read_text(encoding="utf-8")
b1, b2 = block(c1), block(c2)
check("JStarsLauncher.cs has the AutoRes block", b1 is not None)
check("both launchers carry the same AutoRes block", b1 is not None and b1 == b2)


def table(name, src):
    m = re.search(r"static readonly int\[,\] " + name + r" = \{(.*?)\};", src or "")
    return tuple((int(x), int(y)) for x, y in re.findall(r"\{\s*(\d+)\s*,\s*(\d+)\s*\}", m.group(1))) if m else None


check("C# Steps == firstrun.AUTORES_STEPS", table("Steps", b1) == firstrun.AUTORES_STEPS)
check("C# VramCaps == firstrun.AUTORES_VRAM_CAPS", table("VramCaps", b1) == firstrun.AUTORES_VRAM_CAPS)
m = re.search(r"const int UnknownCap = (\d+);", b1 or "")
check("C# UnknownCap == firstrun.AUTORES_UNKNOWN_CAP", bool(m) and int(m.group(1)) == firstrun.AUTORES_UNKNOWN_CAP)
check("JStarsLauncher.cs: AutoRes only without a RES_SCALE line, marked automatic",
      'if (!cur.ContainsKey("RES_SCALE")) { scale = AutoRes.Pick(out autoResNote); AutoRes.MarkAuto(otherLines); }' in c1
      and 'else if (!cur.TryGetValue("RES_SCALE", out s) || !int.TryParse(s, out scale)) scale = 1;' in c1)
check("JStarsLauncher19.cs: AutoRes only without a RES_SCALE line",
      'int ri = cur.TryGetValue("RES_SCALE", out s) ? Array.IndexOf(ResScales, s.Trim()) : Array.IndexOf(ResScales, AutoRes.Pick(out autoResNote).ToString());' in c2
      and 'if (autoResNote != null) AutoRes.MarkAuto(otherLines);' in c2)
for name, c in (("JStarsLauncher.cs", c1), ("JStarsLauncher19.cs", c2)):
    check(f"{name}: AutoRes.Pick is called once (LoadSettings) and its note shown", c.count("AutoRes.Pick(") == 1 and "if (autoResNote != null) Status(autoResNote);" in c)
    check(f"{name}: a resolution chosen in the window drops the automatic marks; the safe-mode note is shown",
          "resBox.SelectedIndexChanged += delegate { if (!loading) AutoRes.PlayerChose(otherLines); SaveIfReady(); };" in c
          and "if (autoResNote == null) autoResNote = AutoRes.SafeNote(otherLines);" in c)
check("JStarsLauncher19.cs: every scale AutoRes can pick is in ResScales",
      all(f'"{s}"' in re.search(r"ResScales = \{(.*?)\};", c2).group(1) for s in ("1", "2", "3")))

sm = (root / "installer/port/jsp/jsp_safemode.h").read_text(encoding="utf-8")
check("the game's safe mode reads the same marks the launchers and firstrun.py write",
      'kKeyAuto = "RES_SCALE_AUTO"' in sm and 'kKeyFrom = "RES_SCALE_SAFE_FROM"' in sm
      and all('"RES_SCALE_AUTO=' in c and '"RES_SCALE_SAFE_FROM=' in c for c in (b1, b2)))

# ---- 2. the rule
CASES = [  # (w, h, vram MB, want)
    (1280, 720, 8192, 1), (1366, 768, 8192, 1), (1600, 900, 8192, 1), (1920, 1080, 8192, 2), (1920, 1200, 8192, 2),
    (2560, 1440, 8192, 2), (2560, 1600, 8192, 2), (3440, 1440, 8192, 2), (3840, 2160, 8192, 3), (5120, 2880, 24576, 3),
    (3840, 1600, 8192, 2), (1080, 1920, 8192, 2), (2160, 3840, 8192, 3),
    (3840, 2160, 0, 2), (1920, 1080, 0, 2), (1280, 720, 0, 1),            # video memory not readable: cap 2
    (3840, 2160, 128, 1), (1920, 1080, 512, 1), (1920, 1080, 1535, 1),   # integrated: 720p
    (1920, 1080, 1536, 2), (3840, 2160, 2048, 2), (3840, 2160, 3583, 2), (3840, 2160, 3584, 3), (3840, 2160, 4096, 3)]
for w, h, v, want in CASES:
    got = firstrun.autores_for(w, h, v)
    check(f"autores_for({w}x{h}, {v} MB) = {want}" + ("" if got == want else f" (got {got})"), got == want)

# ---- 3. display_defaults writes only without a RES_SCALE line
env = {"APPDATA": ""}
with tempfile.TemporaryDirectory() as td:
    td = pathlib.Path(td)

    def run(files, screen=(1920, 1080), vram=8192, e=None):
        d = td / f"c{len(list(td.iterdir()))}"
        d.mkdir()
        if files is not None:
            (d / "play_settings.txt").write_bytes(files.encode())
        lines = firstrun.display_defaults(d, True, env=e or env, screen=screen, vram_mb=vram)
        f = d / "play_settings.txt"
        return d, (f.read_bytes().decode() if f.is_file() else None), lines

    d, t, lines = run(None)
    check("no settings file: written with RES_SCALE=2 for 1080p", t is not None and "RES_SCALE=2\r\nRES_SCALE_AUTO=1\r\n" in t and t.count("RES_SCALE=") == 1)
    check("  the line names the screen and the Display tab", t is not None and "1920x1080" in t and "Display tab" in t and t.splitlines()[0].startswith("#"))
    check("  log line says what was written", any("RES_SCALE=2 (1440p internal)" in ln for ln in lines))
    again = firstrun.display_defaults(d, True, env=env, screen=(3840, 2160), vram_mb=8192)
    check("second run (other screen): file unchanged, kept", (d / "play_settings.txt").read_bytes().decode() == t and any("kept" in ln for ln in again))
    d, t, lines = run("JSP_ROLLBACK=1\r\nJSP_ROLLBACK_RELAY=1")
    check("other lines kept, RES_SCALE added on a new line", t is not None and t.startswith("JSP_ROLLBACK=1\r\nJSP_ROLLBACK_RELAY=1\r\n") and t.endswith("RES_SCALE=2\r\nRES_SCALE_AUTO=1\r\n"))
    for kept in ("RES_SCALE=1\n", "FULLSCREEN=1\nRES_SCALE=1\n", "RES_SCALE = 3\n", "RES_SCALE=\n", "RES_SCALE=1.5\n"):
        d, t, lines = run(kept, screen=(3840, 2160))
        check(f"a RES_SCALE line is a choice: {kept!r} unchanged", t == kept and any("kept" in ln for ln in lines))
    d, t, lines = run("# RES_SCALE=3\n", screen=(3840, 2160))
    check("a commented RES_SCALE is not a choice: 4K screen gets 3", t is not None and t.endswith("RES_SCALE=3\r\nRES_SCALE_AUTO=1\r\n"))
    d, t, lines = run(None, e={"APPDATA": "", "JSP_AUTORES": "0"})
    check("JSP_AUTORES=0: nothing written", t is None and any("skipped" in ln for ln in lines))
    d, t, lines = run(None, screen=(1920, 1080), vram=0)
    check("video memory not known: noted, capped at 2", t is not None and "video memory not known" in t and t.endswith("RES_SCALE=2\r\nRES_SCALE_AUTO=1\r\n"))
    d, t, lines = run(None, screen=(3840, 2160), vram=512)
    check("4K screen, 512 MB (integrated): RES_SCALE=1", t is not None and t.endswith("RES_SCALE=1\r\nRES_SCALE_AUTO=1\r\n"))
    # not portable: the AppData file (settings_file rule 4) when the install folder has none
    d = td / "inst"; d.mkdir(); ad = td / "appdata"
    lines = firstrun.display_defaults(d, False, env={"APPDATA": str(ad)}, screen=(2560, 1440), vram_mb=8192)
    f = ad / "JSP Fan Revival" / "play_settings.txt"
    check("installed (not portable): written to %APPDATA%\\JSP Fan Revival\\play_settings.txt",
          f.is_file() and f.read_text().endswith("RES_SCALE=2\nRES_SCALE_AUTO=1\n") and not (d / "play_settings.txt").exists())

# ---- 4. the C# rule against the Python rule (Windows: the csc of .NET Framework 4, as the installer builds jsp-settings.exe)
csc = None
if os.name == "nt":
    win = os.environ.get("WINDIR", r"C:\Windows")
    csc = next((p for p in (pathlib.Path(win) / "Microsoft.NET" / f / "v4.0.30319" / "csc.exe" for f in ("Framework64", "Framework")) if p.is_file()), None)
if not csc:
    print("note: no .NET Framework csc here (not Windows): the C# tables were compared as text above, not run")
else:
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        src = ("using System; using System.Collections.Generic; using System.Drawing; using System.Runtime.InteropServices; using System.Windows.Forms;\n"
               "namespace AutoResCheck {\n" + b1 + "\n    static class P { static void Main(string[] a) {\n"
               "        for (int i = 0; i + 2 < a.Length; i += 3) Console.WriteLine(AutoRes.ForScreen(int.Parse(a[i]), int.Parse(a[i + 1]), long.Parse(a[i + 2])));\n"
               "        var o = new List<string> { \"FOO=1\", \"RES_SCALE_SAFE_FROM=2\" }; AutoRes.MarkAuto(o); AutoRes.MarkAuto(o); Console.WriteLine(\"MARK \" + string.Join(\",\", o) + \" NOTE \" + (AutoRes.SafeNote(o) ?? \"null\"));\n"
               "        AutoRes.PlayerChose(o); Console.WriteLine(\"CHOSE \" + string.Join(\",\", o) + \" NOTE \" + (AutoRes.SafeNote(o) ?? \"null\"));\n"
               "        string why; int s = AutoRes.Pick(out why); Console.WriteLine(\"PICK \" + s + \" \" + why); } }\n}\n")
        (td / "c.cs").write_text(src, encoding="utf-8")
        r = subprocess.run([str(csc), "/nologo", "/target:exe", "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll", f"/out:{td / 'c.exe'}", str(td / "c.cs")],
                           capture_output=True, text=True)
        check("the AutoRes block compiles on its own (csc, C# 5)", r.returncode == 0)
        if r.returncode == 0:
            args = [str(x) for w, h, v, _ in CASES for x in (w, h, v)]
            out = subprocess.run([str(td / "c.exe")] + args, capture_output=True, text=True).stdout.splitlines()
            got = [int(x) for x in out[:len(CASES)]]
            check("C# AutoRes.ForScreen == firstrun.autores_for on every case", got == [firstrun.autores_for(w, h, v) for w, h, v, _ in CASES])
            mark = out[len(CASES)] if len(out) > len(CASES) else ""
            chose = out[len(CASES) + 1] if len(out) > len(CASES) + 1 else ""
            check("C# MarkAuto adds RES_SCALE_AUTO=1 once; SafeNote names the old 1440p", mark.startswith("MARK FOO=1,RES_SCALE_SAFE_FROM=2,RES_SCALE_AUTO=1 NOTE Safe mode") and "1440p" in mark)
            check("C# PlayerChose drops both marks, no note", chose == "CHOSE FOO=1 NOTE null")
            pick = out[len(CASES) + 2] if len(out) > len(CASES) + 2 else ""
            scr, vram = firstrun.primary_screen(), firstrun.dedicated_vram_mb()
            check(f"this PC: C# Pick and firstrun agree ({pick})", bool(scr) and pick.startswith(f"PICK {firstrun.autores_for(scr[0], scr[1], vram)} ")
                  and f"{scr[0]} x {scr[1]}" in pick)
        else:
            print(r.stdout[-2000:])

print("RESULT:", "ok" if not fails else "FAILED")
sys.exit(1 if fails else 0)
