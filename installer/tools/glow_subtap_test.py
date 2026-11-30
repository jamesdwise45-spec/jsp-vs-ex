#!/usr/bin/env python3
"""Host test of toolkit patch 8008 (GLOW_SUBTAP): the HLSL rewrite of the glow programs and its switch parsing.

    python glow_subtap_test.py TOOLKIT SCRATCH

TOOLKIT is the patched ps3recomp folder (export_toolkit.py output). The 8008 block (glow_subtap_on, gst_paren_end,
glow_subtap_fp) is taken out of TOOLKIT/libs/video/rsx_d3d12_backend.c into SCRATCH, built with a small C harness using
$MINGW_CC, $CC or a cc / gcc / clang on PATH, and run on synthetic shader text (no game data). On Windows the rewritten
shader is also compiled with d3dcompiler_47 (ps_5_0) when that DLL loads. Standard library only.
"""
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
src = (tk / "libs/video/rsx_d3d12_backend.c").read_text(encoding="utf-8", errors="replace")
start = src.find("/* 8008 GLOW_SUBTAP=1")
fn = src.find("static int glow_subtap_fp(", start)
end = src.find("\n}\n", fn)
if start < 0 or fn < 0 or end < 0:
    sys.exit("glow_subtap_test: no 8008 block in %s (is patch 8008 applied?)" % tk)
(scratch / "glow_block.c").write_text(src[start:end + 3], encoding="utf-8")

HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
typedef uint32_t u32; typedef uint8_t u8;
static float s_rs = 1.0f;
#define PS3_LOG_FIRST(n, c) ((n)++ < (c))
#include "glow_block.c"
static char buf[1 << 18];
int main(int argc, char** argv)
{
    if (argc < 3) return 2;
    s_rs = (float)atof(argv[1]);
    if (!strcmp(argv[2], "on")) {
        const int on = glow_subtap_on();
        printf("on=%d n=%d max=%d", on, s_gst_n, s_gst_max);
        for (int i = 0; i < s_gst_n; i++) printf(" %08X%s", s_gst_fh[i], s_gst_blur[i] ? ":b" : "");
        printf("\n");
        return 0;
    }
    if (!strcmp(argv[2], "fp") && argc == 6) {   /* fp IN HEXFH OUT [cap] */
        FILE* f = fopen(argv[3], "rb"); if (!f) return 3;
        const size_t n = fread(buf, 1, sizeof buf - 1, f); buf[n] = 0; fclose(f);
        glow_subtap_on();
        const int r = glow_subtap_fp(buf, sizeof buf, 0x1234u, (u32)strtoul(argv[4], NULL, 16));
        f = fopen(argv[5], "wb"); if (!f) return 3; fputs(buf, f); fclose(f);
        printf("rewrites=%d\n", r);
        return 0;
    }
    return 2;
}
'''
(scratch / "harness.c").write_text(HARNESS, encoding="utf-8")
cc = None
for c in (os.environ.get("MINGW_CC"), os.environ.get("CC"), "cc", "gcc", "clang"):
    if c and shutil.which(c):
        cc = c
        break
if not cc:
    sys.exit("glow_subtap_test: no C compiler (set CC)")
exe = scratch / ("harness.exe" if os.name == "nt" else "harness")
subprocess.run([cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-o", str(exe), str(scratch / "harness.c")],
               check=True, cwd=scratch)

# A synthetic program in the decompiler's style: two 2D reads of units 0 and 1 (one with nested parentheses), a read of
# unit 5, a SampleLevel read and a cube-style read; none of it comes from the game.
PROG = r'''struct PSInput { float4 position : SV_POSITION; float4 tc0 : TEXCOORD0; float4 tc1 : TEXCOORD1; };
Texture2D    rsx_tex[16] : register(t0);
SamplerState rsx_samp[16] : register(s0);
cbuffer RSXFragment : register(b1) {
    float4 rsx_texscale[4];
    float4 rsx_alphatest;
    float4 fp_k[128];
};
float4 _inv(float4 p) { return p * 0.5; }
float4 main(PSInput input) : SV_TARGET {
    float4 h[4];
    { float4 _v = (float4)(rsx_tex[0].Sample(rsx_samp[0], ((input.tc0).xyzw).xy)); h[0].xyzw = _v.xyzw; }
    { float4 _v = (float4)(rsx_tex[1].Sample(rsx_samp[1], (((input.tc1 * _inv(input.position))).xyzw).xy)); h[1].xyzw = _v.xyzw; }
    { float4 _v = (float4)(rsx_tex[5].Sample(rsx_samp[5], ((input.tc0).xyzw).xy)); h[2].xyzw = _v.xyzw; }
    { float4 _v = (float4)(rsx_tex[0].SampleLevel(rsx_samp[0], ((input.tc1).xyzw).xy, 0.0)); h[3].xyzw = _v.xyzw; }
    return h[0] + h[1] + h[2] + h[3] * fp_k[0];
}
'''
inp = scratch / "prog.hlsl"
inp.write_text(PROG, encoding="utf-8", newline="\n")
nodecl = scratch / "nodecl.hlsl"
nodecl.write_text(PROG.replace("float4 rsx_texscale[4];", "float4 rsx_texscale_x[4];"), encoding="utf-8", newline="\n")

fails = 0


def check(name, ok, detail=""):
    global fails
    print("%s  %s%s" % ("ok  " if ok else "FAIL", name, ("" if ok else "  (" + detail + ")")))
    fails += 0 if ok else 1


def run(env_extra, rs, *args):
    env = {k: v for k, v in os.environ.items() if not k.startswith("GLOW_SUBTAP")}
    env.update(env_extra)
    p = subprocess.run([str(exe), str(rs)] + list(args), env=env, capture_output=True, text=True, cwd=scratch)
    return p.stdout.strip(), p.stderr


# switch parsing
out, _ = run({}, 3, "on")
check("unset: off", out.startswith("on=0"), out)
out, _ = run({"GLOW_SUBTAP": "0"}, 3, "on")
check("GLOW_SUBTAP=0: off", out.startswith("on=0"), out)
out, err = run({"GLOW_SUBTAP": "1"}, 1.25, "on")
check("RES_SCALE 1.25: off, says why", out.startswith("on=0") and "below 1.5" in err, out + err)
out, _ = run({"GLOW_SUBTAP": "1"}, 3, "on")
check("default list", out == "on=1 n=4 max=4 1A397F92 DDEF01FF D940AFC5 B207A282:b", out)
out, _ = run({"GLOW_SUBTAP": "1", "GLOW_SUBTAP_FH": "abc,DEF00001:B", "GLOW_SUBTAP_MAX": "9"}, 2, "on")
check("custom list, max capped at 4", out == "on=1 n=2 max=4 00000ABC DEF00001:b", out)
out, _ = run({"GLOW_SUBTAP": "1", "GLOW_SUBTAP_MAX": "1"}, 2, "on")
check("max at least 2", "max=2" in out, out)

# the rewrite
on = {"GLOW_SUBTAP": "1"}
o1 = scratch / "out_resample.hlsl"
out, _ = run(on, 3, "fp", str(inp), "1A397F92", str(o1))
t = o1.read_text(encoding="utf-8")
check("resample program: units 0 and 1 rewritten", out == "rewrites=2", out)
check("unit 0 head", "_gstr(rsx_tex[0], rsx_samp[0], rsx_texscale[0], ((input.tc0).xyzw).xy))" in t)
check("unit 1 keeps its nested argument", "_gstr(rsx_tex[1], rsx_samp[1], rsx_texscale[1], (((input.tc1 * _inv(input.position))).xyzw).xy))" in t)
check("unit 5 untouched", "rsx_tex[5].Sample(rsx_samp[5], ((input.tc0).xyzw).xy)" in t)
check("SampleLevel untouched", "rsx_tex[0].SampleLevel(rsx_samp[0], ((input.tc1).xyzw).xy, 0.0)" in t)
check("helpers prepended once", t.count("float4 _gst_avg(") == 1 and t.startswith("float4 _gst_avg("))
check("resample: off where sizes match", "return _gst_avg(t, s, uv, ts, ts.w < 0.5);" in t)
check("cap from GLOW_SUBTAP_MAX", "min(floor(ts.z + 0.5), 4.0)" in t)
undo = re.sub(r"_gst[rb]\(rsx_tex\[(\d)\], rsx_samp\[\d\], rsx_texscale\[\d\], ", r"rsx_tex[\1].Sample(rsx_samp[\1], ", t[t.find("struct PSInput"):])
check("nothing else changed", undo == PROG)
o2 = scratch / "out_blur.hlsl"
out, _ = run(on, 3, "fp", str(inp), "B207A282", str(o2))
t2 = o2.read_text(encoding="utf-8")
check("blur program (:b): _gstb", out == "rewrites=2" and "_gstb(rsx_tex[0]" in t2 and "_gstr(rsx_tex" not in t2[t2.find("struct"):], out)
o3 = scratch / "out_unlisted.hlsl"
out, _ = run(on, 3, "fp", str(inp), "12345678", str(o3))
check("unlisted program unchanged", out == "rewrites=0" and o3.read_text(encoding="utf-8") == PROG, out)
o4 = scratch / "out_nodecl.hlsl"
out, _ = run(on, 3, "fp", str(nodecl), "1A397F92", str(o4))
check("no rsx_texscale[4] declared: unchanged", out == "rewrites=0" and o4.read_text(encoding="utf-8") == nodecl.read_text(encoding="utf-8"), out)
o5 = scratch / "out_off.hlsl"
out, _ = run({}, 3, "fp", str(inp), "1A397F92", str(o5))
check("switch off: unchanged", out == "rewrites=0" and o5.read_text(encoding="utf-8") == PROG, out)

# Windows: the rewritten shaders compile (ps_5_0)
if os.name == "nt":
    try:
        import ctypes
        d = ctypes.WinDLL("d3dcompiler_47.dll")
    except OSError:
        d = None
        print("skip  d3dcompiler_47 not available")
    if d:
        D = d.D3DCompile
        D.argtypes = [ctypes.c_char_p, ctypes.c_size_t, ctypes.c_char_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_char_p,
                      ctypes.c_char_p, ctypes.c_uint, ctypes.c_uint, ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_void_p)]
        for f in (inp, o1, o2):
            code, err = ctypes.c_void_p(), ctypes.c_void_p()
            b = f.read_bytes()
            hr = D(b, len(b), f.name.encode(), None, None, b"main", b"ps_5_0", 1 << 15, 0, ctypes.byref(code), ctypes.byref(err))
            check("d3dcompiler ps_5_0: " + f.name, (hr & 0xFFFFFFFF) == 0, "hr %08X" % (hr & 0xFFFFFFFF))

print("RESULT: %s" % ("ok" if not fails else "%d failed" % fails))
sys.exit(1 if fails else 0)
