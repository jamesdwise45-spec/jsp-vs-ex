#!/usr/bin/env python3
"""Checks the refresh-rate note and the one-click "Fullscreen (smoothest)" (toolkit patch 8051, REFRESH_MATCH=auto).

    python refresh_match_test.py [REPO_ROOT]

1. Both launchers (JStarsLauncher.cs, JStarsLauncher19.cs) carry the same RefreshMatch block and the same Display-tab lines (the note
   beside "Display mode", the link that writes REFRESH_MATCH=auto and ticks Fullscreen), and neither owns the REFRESH_MATCH line (it
   stays in otherLines, so a hand-written value survives a save).
2. One rule everywhere: the "even" test of firstrun.py, the C# block and the game's picker (rsx_refresh_pick.h in patch 8051) is the
   same expression; firstrun.refresh_note on a table of rates; the registry lists REFRESH_MATCH as presentation only; the patch reads
   REFRESH_MATCH=auto / 1 and only changes the mode from win_set_fullscreen and focus-back (never for a window).
3. Windows only (the .NET Framework 4 csc): the C# block compiled on its own gives the same answers as firstrun.py, reads the same
   current rate as firstrun.primary_refresh(), UseSmoothest / On behave, and the note and the link fit their rows at 96 dpi.
Standard library only. Changes no display setting.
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
    a = text.find("    // ---- RefreshMatch:")
    b = text.find("    // ---- end RefreshMatch")
    return text[a:b].replace("\r\n", "\n") if a >= 0 and b > a else None


def ui(text):
    a = text.find("            // RefreshMatch (toolkit 8051)")
    b = text.find("                p.Controls.Add(smoothLink);\n            }", a) if a >= 0 else -1
    return text[a:b].replace("\r\n", "\n") if a >= 0 and b > a else None


c1 = (root / "launcher/JStarsLauncher.cs").read_text(encoding="utf-8").replace("\r\n", "\n")
c2 = (root / "launcher/JStarsLauncher19.cs").read_text(encoding="utf-8").replace("\r\n", "\n")
b1, b2 = block(c1), block(c2)
check("JStarsLauncher.cs has the RefreshMatch block", b1 is not None)
check("both launchers carry the same RefreshMatch block", b1 is not None and b1 == b2)
u1, u2 = ui(c1), ui(c2)
check("both launchers carry the same Display-tab note and link", u1 is not None and u1 == u2)
for name, c, u in (("JStarsLauncher.cs", c1, u1), ("JStarsLauncher19.cs", c2, u2)):
    u = u or ""
    check(f"{name}: the note comes from RefreshMatch.Note(RefreshMatch.CurrentHz()), right after the Display mode radio buttons",
          "p.Controls.Add(rbWindow); p.Controls.Add(rbFull);\n            // RefreshMatch (toolkit 8051)" in c
          and "string refreshNote = RefreshMatch.Note(RefreshMatch.CurrentHz());" in u and c.count("RefreshMatch.CurrentHz()") == 1)
    check(f"{name}: the link is 'Fullscreen (smoothest)' and writes REFRESH_MATCH=auto, ticks Fullscreen and saves",
          'Text = "Fullscreen (smoothest)"' in u
          and "smoothLink.LinkClicked += delegate { RefreshMatch.UseSmoothest(otherLines); rbFull.Checked = true; SaveIfReady();" in u)
    lm = re.search(r'if \(k == "RES_SCALE".*?\)\n\s*cur\[k\] = v;', c, re.S)
    check(f"{name}: REFRESH_MATCH is not a key the window owns (kept in otherLines)", bool(lm) and "REFRESH_MATCH" not in lm.group(0)
          and "lines.AddRange(otherLines);" in c)

# ---- 2. one rule
EVEN_PY = "hz >= 30 and (hz % 30 == 0 or (hz + 1) % 30 == 0)"
EVEN_C = "hz >= 30 && (hz % 30 == 0 || (hz + 1) % 30 == 0)"
fr = (root / "installer/tools/firstrun.py").read_text(encoding="utf-8")
check("firstrun.refresh_even is the shared expression", f"    return {EVEN_PY}\n" in fr.replace("\r\n", "\n"))
check("C# RefreshMatch.Even is the shared expression", f"return {EVEN_C}; }}" in (b1 or ""))
patch = (root / "installer/port/patches/8051-d3d12-fullscreen-refresh-match.patch").read_text(encoding="utf-8").replace("\r\n", "\n")
check("rsx_refresh_pick.h rrp_even is the shared expression", f"+    return {EVEN_C};\n" in patch)
check("the patch reads REFRESH_MATCH=auto or 1, off otherwise",
      'getenv("REFRESH_MATCH"); v = (e && (!_stricmp(e, "auto") || !strcmp(e, "1"))) ? 1 : 0;' in patch)
applies = re.findall(r"^\+.*refresh_apply\((\w+), \"([^\"]+)\"\)", patch, re.M)
check("the mode changes only from win_set_fullscreen (on) and focus back while fullscreen",
      sorted(w for _h, w in applies) == ["focus back", "fullscreen"]
      and '+    if (on) refresh_apply(h, "fullscreen");   /* 8051 */' in patch
      and '+        else if (s_win_full) refresh_apply(hwnd, "focus back");' in patch)
check("the mode is temporary (CDS_FULLSCREEN) and put back on window, focus lost, shutdown and exit",
      "ChangeDisplaySettingsExA(dev, &d, NULL, CDS_FULLSCREEN, NULL)" in patch and "CDS_UPDATEREGISTRY" not in patch
      and all(f'refresh_restore("{w}")' in patch for w in ("window", "focus lost", "shutdown", "exit")))
reg = (root / "installer/port/jsp/jsp_session_registry.h").read_text(encoding="utf-8")
check("jsp_session_registry.h lists REFRESH_MATCH as presentation only",
      re.search(r'\{ "REFRESH_MATCH", "video: presentation only[^"]*" \}', reg) is not None)

NOTE_CASES = [  # (hz, note or None)
    (0, None), (1, None), (30, None), (59, None), (60, None), (90, None), (119, None), (120, None), (180, None), (239, None), (240, None),
    (144, "Your screen runs at 144 Hz. For smoother motion, use 120 Hz or 240 Hz, or Fullscreen."),
    (165, "Your screen runs at 165 Hz. For smoother motion, use 120 Hz or 240 Hz, or Fullscreen."),
    (100, "Your screen runs at 100 Hz. For smoother motion, use 120 Hz or 240 Hz, or Fullscreen."),
    (75, "Your screen runs at 75 Hz. For smoother motion, use 60 Hz, or Fullscreen."),
    (50, "Your screen runs at 50 Hz. For smoother motion, use 60 Hz, or Fullscreen."),
    (280, "Your screen runs at 280 Hz. For smoother motion, use 120 Hz or 240 Hz, or Fullscreen."),
]
for hz, want in NOTE_CASES:
    got = firstrun.refresh_note(hz)
    check(f"refresh_note({hz}) = {want!r}" + ("" if got == want else f" (got {got!r})"), got == want)
check("refresh_even: 144 / 165 / 75 uneven, 60 / 120 / 240 / 59 / 119 even",
      not any(firstrun.refresh_even(h) for h in (144, 165, 75, 100, 50)) and all(firstrun.refresh_even(h) for h in (60, 120, 240, 59, 119)))

# ---- 3. the C# block against the Python rule (Windows: the csc of .NET Framework 4, as the installer builds jsp-settings.exe)
csc = None
if os.name == "nt":
    win = os.environ.get("WINDIR", r"C:\Windows")
    csc = next((p for p in (pathlib.Path(win) / "Microsoft.NET" / f / "v4.0.30319" / "csc.exe" for f in ("Framework64", "Framework")) if p.is_file()), None)
if not csc:
    print("note: no .NET Framework csc here (not Windows): the C# block was compared as text above, not run")
else:
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        src = ("using System; using System.Collections.Generic; using System.Drawing; using System.Runtime.InteropServices; using System.Windows.Forms;\n"
               "namespace RefreshCheck {\n" + b1 + "\n    static class P { static void Main(string[] a) {\n"
               "        for (int i = 0; i < a.Length; i++) { int hz = int.Parse(a[i]); Console.WriteLine((RefreshMatch.Even(hz) ? \"1\" : \"0\") + \"|\" + (RefreshMatch.Note(hz) ?? \"null\")); }\n"
               "        Console.WriteLine(\"HZ \" + RefreshMatch.CurrentHz());\n"
               "        var o = new List<string> { \"FOO=1\", \"REFRESH_MATCH=off\" }; bool before = RefreshMatch.On(o); RefreshMatch.UseSmoothest(o); RefreshMatch.UseSmoothest(o);\n"
               "        Console.WriteLine(\"SMOOTH \" + before + \" \" + RefreshMatch.On(o) + \" \" + string.Join(\",\", o));\n"
               "        Console.WriteLine(\"ON \" + RefreshMatch.On(new List<string> { \"REFRESH_MATCH = 1\" }) + \" \" + RefreshMatch.On(new List<string> { \"REFRESH_MATCH=Auto\" }) + \" \" + RefreshMatch.On(new List<string>()));\n"
               "        using (var f9 = new Font(\"Segoe UI\", 9F)) using (var f8 = new Font(\"Segoe UI\", 8F)) using (var g = Graphics.FromHwnd(IntPtr.Zero)) {\n"
               "            double k = g.DpiX / 96.0;\n"
               "            Console.WriteLine(\"W \" + (int)(TextRenderer.MeasureText(RefreshMatch.Note(165), f8).Width / k) + \" \"\n"
               "                + (int)(TextRenderer.MeasureText(\"Fullscreen (borderless; F11 switches in the game)\", f9).Width / k) + \" \"\n"
               "                + (int)(TextRenderer.MeasureText(\"Fullscreen (smoothest)\", f9).Width / k)); } } }\n}\n")
        (td / "c.cs").write_text(src, encoding="utf-8")
        r = subprocess.run([str(csc), "/nologo", "/target:exe", "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll", f"/out:{td / 'c.exe'}", str(td / "c.cs")],
                           capture_output=True, text=True)
        check("the RefreshMatch block compiles on its own (csc, C# 5)", r.returncode == 0)
        if r.returncode == 0:
            hzs = [hz for hz, _ in NOTE_CASES] + [29, 31, 89, 91, 150, 170, 210, 360]
            out = subprocess.run([str(td / "c.exe")] + [str(h) for h in hzs], capture_output=True, text=True).stdout.splitlines()
            want = [("1" if firstrun.refresh_even(h) else "0") + "|" + (firstrun.refresh_note(h) or "null") for h in hzs]
            check("C# Even / Note == firstrun.refresh_even / refresh_note on every rate", out[:len(hzs)] == want)
            rest = dict(ln.split(" ", 1) for ln in out[len(hzs):] if " " in ln)
            mine = firstrun.primary_refresh()
            check(f"this PC: C# CurrentHz and firstrun.primary_refresh agree ({rest.get('HZ')} Hz)", rest.get("HZ") == str(mine) and mine > 1)
            check("UseSmoothest replaces REFRESH_MATCH=off with one REFRESH_MATCH=auto; On follows",
                  rest.get("SMOOTH") == "False True FOO=1,REFRESH_MATCH=auto")
            check("On reads 'REFRESH_MATCH = 1' and 'Auto', not an empty list", rest.get("ON") == "True True False")
            w = [int(x) for x in rest.get("W", "9999 9999 9999").split()]
            # the note starts at x 110 in a 616-wide tab (12 padding); the link at x 450, after the Fullscreen radio (x 110, ~18 for its circle)
            check(f"the 165 Hz note fits its row at 96 dpi ({w[0]} <= 494)", w[0] <= 494)
            check(f"the link does not overlap the Fullscreen radio ({110 + 18 + w[1]} < 450) and fits the tab ({450 + w[2]} <= 604)",
                  110 + 18 + w[1] < 450 and 450 + w[2] <= 604)
        else:
            print(r.stdout[-2000:])

print("RESULT:", "ok" if not fails else "FAILED")
sys.exit(1 if fails else 0)
