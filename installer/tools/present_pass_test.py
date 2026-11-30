#!/usr/bin/env python3
"""Runs present_pass_test.c: the present pass of toolkit patches 8001/8003/8004/8005/8007 on the WARP rasterizer (Windows only).

    python present_pass_test.py TOOLKIT SCRATCH

TOOLKIT is the patched ps3recomp folder (export_toolkit.py output). The vertex and pixel shader text is taken out of
TOOLKIT/libs/video/rsx_d3d12_backend.c (the vs[] / ps[] string literals after the "8001 DOWNSAMPLE" marker) into SCRATCH, the C
test is built there with $MINGW_CC (CI's llvm-mingw), $CC or a cc / gcc / clang on PATH, linked with d3d11 and d3dcompiler, and
run in SCRATCH. Its exit code is this script's. Standard library only.
"""
import ast
import os
import pathlib
import re
import shutil
import subprocess
import sys

if len(sys.argv) != 3:
    sys.exit(__doc__)
tk, scratch = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
scratch.mkdir(parents=True, exist_ok=True)
if os.name != "nt":
    sys.exit("present_pass_test: Windows only (D3D11 WARP and d3dcompiler)")

src = (tk / "libs/video/rsx_d3d12_backend.c").read_text(encoding="utf-8", errors="replace")
start = src.find("8001 DOWNSAMPLE: present-time filter")
if start < 0:
    sys.exit("present_pass_test: no 8001 present pass in this toolkit")
for name in ("vs", "ps"):
    i = src.index("static const char %s[] =" % name, start)
    j = src.index(";\n", i)
    lits = re.findall(r'"((?:[^"\\]|\\.)*)"', src[i:j])
    (scratch / ("ds_%s.hlsl" % name)).write_text("".join(ast.literal_eval('"' + l + '"') for l in lits), encoding="ascii")

cc = os.environ.get("MINGW_CC") or os.environ.get("CC") or shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
if not cc:
    sys.exit("present_pass_test: no C compiler (set MINGW_CC or CC)")
exe = scratch / "present_pass_test.exe"
c = pathlib.Path(__file__).resolve().with_name("present_pass_test.c")
r = subprocess.run([cc, "-O1", str(c), "-o", str(exe), "-ld3d11", "-ld3dcompiler", "-lm"], capture_output=True, text=True)
if r.returncode != 0:
    print(r.stdout + r.stderr)
    sys.exit("present_pass_test: build failed")
r = subprocess.run([str(exe)], cwd=scratch)
sys.exit(r.returncode)
