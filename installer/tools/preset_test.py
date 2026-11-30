#!/usr/bin/env python3
"""Checks the launcher's "Remaster" look preset (graphics lane 1; owner 2026-11-29: "Yes, add the preset (Recommended)").

    python preset_test.py [REPO_ROOT]

1. JStarsLauncher.cs carries the RemasterPreset block and the form block, and both hooks: the row at the top of the Graphics
   tab and PresetInit() after the settings are loaded.
2. Every preset key is presentation-only in jsp_session_registry.h (so it never blocks or desyncs rollback), is read by a toolkit
   patch of this tree, is not a *_LOG diagnostic, and PACE is not in it.
3. Off by default: firstrun.py writes none of the keys, and the window writes them only through the preset (OtherSet).
4. Windows only (the .NET Framework 4 csc): the block compiled on its own gives the expected Stock / On / Custom on a table of
   settings, and the whole launcher compiles (as the installer builds jsp-settings.exe from it).
Standard library only.
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile

root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2])
fails = []


def check(name, ok):
    print(("ok   " if ok else "FAIL ") + name)
    if not ok:
        fails.append(name)


def between(text, a, b):
    i = text.find(a)
    j = text.find(b, i + 1) if i >= 0 else -1
    return text[i:j].replace("\r\n", "\n") if i >= 0 and j > i else None


src = (root / "launcher/JStarsLauncher.cs").read_text(encoding="utf-8")
blk = between(src, "    // ---- RemasterPreset:", "    // ---- end RemasterPreset")
form = between(src, "        // ---- Remaster preset (form)", "        // ---- end Remaster preset (form)")
check("JStarsLauncher.cs has the RemasterPreset block (once)", blk is not None and src.count("// ---- RemasterPreset:") == 1)
check("JStarsLauncher.cs has the Remaster preset (form) block (once)", form is not None and src.count("// ---- Remaster preset (form)") == 1)
gt = between(src, "TabPage BuildGraphicsTab()", "return p;")
check("the preset row is the first row of the Graphics tab", gt is not None and "int y = 16;\n            y = PresetRow(p, y);" in gt)
check("PresetInit() runs once, right after the settings are loaded",
      src.count("PresetInit();") == 1 and re.search(r"LoadOnline\(\);\s*loading = false;\s*PresetInit\(\);", src) is not None)

m = re.search(r"public static readonly string\[\] Keys = \{(.*?)\};", blk or "")
keys = re.findall(r'"([A-Z0-9_]+)"', m.group(1)) if m else []
m2 = re.search(r"static readonly string\[\] Values = \{(.*?)\};", blk or "")
vals = re.findall(r'"([^"]*)"', m2.group(1)) if m2 else []
check(f"keys and values pair up ({keys} = {vals})", len(keys) >= 1 and len(keys) == len(vals))

reg = (root / "installer/port/jsp/jsp_session_registry.h").read_text(encoding="utf-8")
patches = "".join(p.read_text(encoding="utf-8", errors="replace") for p in (root / "installer/port/patches").glob("*.patch"))
for k in keys:
    line = next((l for l in reg.splitlines() if f'"{k}"' in l), "")
    check(f"{k}: presentation only in the session registry", "presentation only" in line)
    check(f"{k}: read by a toolkit patch of this tree", f'getenv("{k}")' in patches)
    check(f"{k}: not a diagnostic", not k.endswith("_LOG"))
check("PACE is not in the preset", "PACE" not in keys)

fr = (root / "installer/tools/firstrun.py").read_text(encoding="utf-8")
check("off by default: firstrun.py writes none of the preset keys", not any(re.search(rf"\b{k}\b", fr) for k in keys))
outside = src.replace(form or "", "").replace(blk or "", "")
check("off by default: the window writes the keys only through the preset",
      not any(re.search(rf'"{k}=', outside) or re.search(rf'OtherSet\("{k}"', outside) for k in keys))

# ---- 4. the rule and the whole launcher with the csc of .NET Framework 4 (C# 5), as the installer builds jsp-settings.exe
CASES = [  # settings (key=value), Full-size effects, SHADOW_SCALE, expected
    ({}, True, 2, "0"),
    ({"DOWNSAMPLE": "1"}, True, 2, "0"),
    ({"DOWNSAMPLE": "0"}, True, 2, "2"),
    ({"FX_SOFT": "1"}, True, 2, "2"),
    ({"CEL_SMOOTH": "0", "FX_SOFT": "0"}, False, 1, "0"),
    ({k: v for k, v in zip(keys, vals)}, True, 2, "1"),
    ({k: v for k, v in zip(keys, vals)}, True, 4, "1"),
    ({k: v for k, v in zip(keys, vals)}, False, 2, "2"),
    ({k: v for k, v in zip(keys, vals)}, True, 1, "2"),
    (dict({k: v for k, v in zip(keys, vals)}, CEL_SMOOTH="2"), True, 2, "2"),
]
csc = None
if os.name == "nt":
    win = os.environ.get("WINDIR", r"C:\Windows")
    csc = next((p for p in (pathlib.Path(win) / "Microsoft.NET" / f / "v4.0.30319" / "csc.exe" for f in ("Framework64", "Framework")) if p.is_file()), None)
if not csc:
    print("note: no .NET Framework csc here (not Windows): the rule was checked as text only")
else:
    with tempfile.TemporaryDirectory() as td:
        td = pathlib.Path(td)
        drv = ("using System; using System.Collections.Generic;\nnamespace PresetCheck {\n" + (blk or "") +
               "\n    static class P { static void Main(string[] a) {\n"
               "        for (int i = 0; i + 2 < a.Length; i += 3) {\n"
               "            var d = new Dictionary<string, string>();\n"
               "            foreach (string kv in a[i].Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries)) { int e = kv.IndexOf('='); d[kv.Substring(0, e)] = kv.Substring(e + 1); }\n"
               "            Console.WriteLine(RemasterPreset.State(delegate(string k) { string v; return d.TryGetValue(k, out v) ? v : null; }, a[i + 1] == \"1\", int.Parse(a[i + 2])));\n"
               "        } } }\n}\n")
        (td / "c.cs").write_text(drv, encoding="utf-8")
        r = subprocess.run([str(csc), "/nologo", "/target:exe", f"/out:{td / 'c.exe'}", str(td / "c.cs")], capture_output=True, text=True)
        check("the RemasterPreset block compiles on its own (csc, C# 5)", r.returncode == 0)
        if r.returncode == 0:
            args = []
            for s, fx, sh, _ in CASES:
                args += [",".join(f"{k}={v}" for k, v in s.items()) or ",", "1" if fx else "0", str(sh)]
            out = subprocess.run([str(td / "c.exe")] + args, capture_output=True, text=True).stdout.split()
            for (s, fx, sh, want), got in zip(CASES, out + [""] * len(CASES)):
                check(f"State({s}, full-size effects {fx}, shadows {sh}) = {('Stock', 'On', 'Custom')[int(want)]}", got == want)
        else:
            print(r.stdout[-2000:])
        r = subprocess.run([str(csc), "/nologo", "/target:winexe", "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll",
                            f"/out:{td / 'l.exe'}", str(root / "launcher/JStarsLauncher.cs")], capture_output=True, text=True)
        check("the whole launcher compiles (csc, C# 5)", r.returncode == 0)
        if r.returncode != 0:
            print(r.stdout[-2000:])

print("RESULT:", "ok" if not fails else "FAILED")
sys.exit(1 if fails else 0)
