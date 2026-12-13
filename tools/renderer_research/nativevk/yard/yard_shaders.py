#!/usr/bin/env python3
"""Offline SPIR-V generator for the Vulkan rail-yard draw (yardvk::Draw).

Extracts the HLSL from r5_yard.h (yard::shader, R"HLSL( ... )HLSL"), rewrites the
single cbuffer into a Vulkan push-constant block, compiles VSMain/PSMain with
DXC (-spirv, Vulkan 1.3), validates both modules with spirv-val and writes an
embeddable C++ header (uint32_t arrays). Nothing is read at runtime.

CLI:
  python yard_shaders.py --header <r5_yard.h> --out <build>/yard_spv.h
         [--dxc PATH] [--spirv-val PATH] [--spirv-dis PATH]

  --header    r5_yard.h (ogsr_engine/Layers/xrRenderDX10/r5_yard.h)
  --out       output header; parent directories are created
  --dxc       default: $VULKAN_SDK/Bin/dxc, else dxc on PATH
  --spirv-val default: next to dxc, else on PATH (validation is mandatory)
Exit code 0 on success; any failure raises/returns non-zero and removes --out.

Output header (namespace yardvk::spv):
  inline constexpr std::uint32_t vs[], ps[];   // SPIR-V words
  inline constexpr std::size_t   vs_words, ps_words;
  inline constexpr const char*   hlsl_sha256;  // hash of the source HLSL
Entry point of both modules is "main" (DXC renames VSMain/PSMain via -fspv-entrypoint-name).
Push constants: one VERTEX-stage block of 64 bytes (four float4 rows of the
row-major view-projection matrix, rows 0..3 as in yard::camera()).

Author: Claude Sonnet 5.5 (Anthropic).
"""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile

# The cbuffer is rewritten into four float4 rows so the host layout is exactly
# yard::camera()'s 16 floats, with no row/column-major ambiguity in SPIR-V.
CBUFFER_OLD = re.compile(
    r"cbuffer\s+Frame\s*:\s*register\(b0\)\s*\{\s*row_major\s+float4x4\s+vp;\s*\};")
CBUFFER_NEW = (
    "struct FramePC { float4 r0; float4 r1; float4 r2; float4 r3; };\n"
    "[[vk::push_constant]] FramePC pc;\n")
MUL_OLD = "o.clip  = mul(float4(i.pos, 1.0f), vp);"
MUL_NEW = "o.clip  = i.pos.x * pc.r0 + i.pos.y * pc.r1 + i.pos.z * pc.r2 + pc.r3;"




def find_tool(name, explicit, hint_dirs):
    if explicit:
        return explicit
    for d in hint_dirs:
        if d:
            for ext in ("", ".exe"):
                p = os.path.join(d, name + ext)
                if os.path.isfile(p):
                    return p
    p = shutil.which(name)
    if not p:
        raise SystemExit(f"{name} not found; pass --{name.replace('_', '-')}")
    return p


def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit(f"command failed: {' '.join(cmd)}\n{r.stdout}{r.stderr}")
    return r.stderr


def extract_hlsl(path):
    text = open(path, encoding="utf-8").read()
    m = re.search(r'R"HLSL\((.*?)\)HLSL"', text, re.S)
    if not m:
        raise SystemExit("no R\"HLSL( ... )HLSL\" block in " + path)
    return m.group(1)


def rewrite(hlsl):
    hlsl, n1 = CBUFFER_OLD.subn(lambda _: CBUFFER_NEW, hlsl)
    if n1 != 1 or MUL_OLD not in hlsl:
        raise SystemExit("r5_yard.h HLSL changed: cbuffer/mul patterns no longer match")
    hlsl = hlsl.replace(MUL_OLD, MUL_NEW)
    return hlsl  # Keep the shared pixel shader, including SV_Position.w.


def read_words(path):
    data = open(path, "rb").read()
    if len(data) < 20 or len(data) % 4 or data[:4] != b"\x03\x02\x23\x07":
        raise SystemExit("bad SPIR-V: " + path)
    return [int.from_bytes(data[i:i + 4], "little") for i in range(0, len(data), 4)]


def array(name, words):
    lines = []
    for i in range(0, len(words), 8):
        lines.append("    " + ", ".join(f"0x{w:08x}u" for w in words[i:i + 8]) + ",")
    return f"inline constexpr std::uint32_t {name}[{len(words)}] = {{\n" + "\n".join(lines) + "\n};\n"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--header", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--dxc")
    ap.add_argument("--spirv-val", dest="spirv_val")
    a = ap.parse_args()
    sdk = os.environ.get("VULKAN_SDK")
    dxc = find_tool("dxc", a.dxc, [os.path.join(sdk, "Bin") if sdk else None])
    val = find_tool("spirv-val", a.spirv_val, [os.path.dirname(dxc)])
    src = extract_hlsl(a.header)
    sha = hashlib.sha256(src.encode()).hexdigest()
    hlsl = rewrite(src)
    out = {}
    with tempfile.TemporaryDirectory(prefix="yard_spv_") as tmp:
        hp = os.path.join(tmp, "yard.hlsl")
        open(hp, "w", newline="\n").write(hlsl)
        for stage, profile, entry in (("vs", "vs_6_0", "VSMain"), ("ps", "ps_6_0", "PSMain")):
            sp = os.path.join(tmp, stage + ".spv")
            run([dxc, "-spirv", "-fvk-use-dx-position-w", "-T", profile, "-E", entry, "-O3", "-fspv-target-env=vulkan1.3",
                 "-fspv-entrypoint-name=main", hp, "-Fo", sp])
            run([val, "--target-env", "vulkan1.3", sp])
            out[stage] = read_words(sp)
    os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
    body = ("// Generated by yard_shaders.py from r5_yard.h; do not edit. Validated with spirv-val (vulkan1.3).\n"
            "#pragma once\n#include <cstddef>\n#include <cstdint>\nnamespace yardvk::spv {\n"
            + array("vs", out["vs"]) + array("ps", out["ps"])
            + f"inline constexpr std::size_t vs_words = {len(out['vs'])};\n"
            + f"inline constexpr std::size_t ps_words = {len(out['ps'])};\n"
            + f'inline constexpr const char* hlsl_sha256 = "{sha}";\n}}\n')
    tmp_out = a.out + ".tmp"
    open(tmp_out, "w", newline="\n").write(body)
    os.replace(tmp_out, a.out)
    print(f"wrote {a.out}: vs {len(out['vs'])} words, ps {len(out['ps'])} words")


if __name__ == "__main__":
    sys.exit(main())
