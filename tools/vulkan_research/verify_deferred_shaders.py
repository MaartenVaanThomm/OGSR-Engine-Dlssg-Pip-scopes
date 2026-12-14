"""Verify the deferred level-lighting shader build with real SDK tools.

GLM-5.3-flash (T3 Code), worker N71Shaders, December 2026.
Reuses the verify_skin_shaders.py harness shape (Gemini 4 Hydrogen (Medium),
December 2026). The shader sources are the eight imported DX12 N7 M1 headers
(Muse Spark 1.3 (T3 Code harness)); the reuse experiment follows
docs/renderer/vulkan/N7.md (GPT-6.3 Astra (Codex)).

Runs compile_deferred.py (dxc, spirv-val, spirv-dis reflection) against
copies of the eight ogsr_engine/Include/level_*_shader.h headers, byte-compares
the fresh header with the built one to fail closed on a stale header, checks
determinism in a second scratch directory, asserts the 22 module arrays in
experiment order with the byte-identical rigid/skin PN pair, pins exact source
lines that SPIR-V reflection cannot see (the SDR mapping and unclamped linear
scene, the light-loop raw row stride and attenuation floor, the PN prototype
conversion guards and negative cull factors, the skin bone palettes and
ordered-dot chains, the cutout clip and the weather constants), then corrupts
the sources or the build flags in negative controls that must each be rejected
with its documented contract reason or visibly drift the rebuilt header, and
leave no stale header behind.

Usage: python -B verify_deferred_shaders.py BUILT_HEADER
"""
import argparse
import hashlib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HEADERS = ("level_gbuffer_shader.h", "level_deferred_shader.h",
           "level_weather_shader.h", "level_surface_shader.h",
           "level_model_shader.h", "level_rigid_shader.h",
           "level_skin_shader.h", "level_model_pn_shader.h")
SCRIPTS = ("compile_surface.py", "compile_deferred.py")
SOURCES = HEADERS + SCRIPTS

ARRAY_ORDER = (
    "deferredVSMain", "deferredPSAccum", "deferredPSResolve", "deferredPSDisplay",
    "weatherVSSky", "weatherPSSky", "weatherVSCloud", "weatherPSCloud",
    "weatherVSFull", "weatherPSFull",
    "surfaceVSMain", "surfaceVSTree", "surfacePSMain", "surface28VSMain",
    "rigidVSDeferred", "rigidPSDeferred", "skinVSDeferred", "skinPSDeferred",
    "rigidHSModel", "rigidDSModel", "skinHSModel", "skinDSModel",
)
PN_IDENTICAL_PAIRS = (("rigidHSModel", "skinHSModel"),
                      ("rigidDSModel", "skinDSModel"))

PINS = {
    "level_gbuffer_shader.h": (
        "float invL1 = 1.0f / (abs(n.x) + abs(n.y) + abs(n.z));",
        "x = (1.0f - abs(oy)) * sx;",
    ),
    "level_deferred_shader.h": (
        "return pow(max(c, 0.0f), 2.2f);",
        "return pow(saturate(c), 0.45454545f);",
        "float rsqr = max(rsqrTrue, 0.1f);",
        "for (uint i = 0; i < count; ++i)",
        "uint base = i * 64u;",
        "return float4(scene, 1.0f);",
        "return float4(N7ToSdr(s), 1.0f);",
        "scene += N7HemiAmbient(albGloss, surf.y, surf.x, wn, wpnt, sunColor.w);",
        "if (fogNear != 0.0f || fogFar != 0.0f)",
        "if (sunActive != 0)",
        "float4 acc = gAccumulated.Load(int3(px, 0));",
    ),
    "level_model_pn_shader.h": (
        '[partitioning("pow2")]',
        '[outputtopology("triangle_ccw")]',
        "data.innerFactor = pnFactor;",
        "data.edgeFactor[0] = -1.0f;",
        "data.innerFactor = -1.0f;",
    ),
    "level_model_shader.h": (
        "depth = viewDepth + viewN.z * 0.025f;",
        "depth = viewDepth + viewN.z * height * 0.05f;",
    ),
    "level_rigid_shader.h": (
        "row_major float4x4 previous;",
        "orderedDot3(input.normal, float3(world[0][0], world[1][0], world[2][0])),",
        "float4 viewRotation[3];",
    ),
    "level_skin_shader.h": (
        "float4 current[384];",
        "float4 previousPalette[384];",
        "orderedDot4(pin, current[base]),",
    ),
    "level_surface_shader.h": (
        "clip(baseTexture.Sample(smp_base, input.texcoord).a - alphaRef);",
        "SamplerState smp_hemi : register(s1);",
        "orderedDot3(input.instance0.xyz, objectNormal),",
    ),
    "level_weather_shader.h": (
        "float(packed & 0xFFu) / 255.0f,",
        "wp.z = wp.w;",
        "c.a *= pow(pos.y, 25.0f);",
    ),
}

# (label, file, old, new, expected): expected is the documented contract
# reason that must appear on stderr when the control must fail the build,
# or "drift" when the rebuilt header must differ from the built one.
CONTROLS = (
    ("regb0", "level_rigid_shader.h",
     "cbuffer LevelRigidConstants : register(b0)",
     "cbuffer LevelRigidConstants : register(b7)",
     "differ from the pinned"),
    ("regt0", "level_deferred_shader.h",
     "Texture2D<uint> gObjectId : register(t0);",
     "Texture2D<uint> gObjectId : register(t1);",
     "duplicate descriptor binding"),
    ("regs0", "level_deferred_shader.h",
     "SamplerState gSmp : register(s0);",
     "SamplerState gSmp : register(s1);",
     "differ from the pinned"),
    ("imgcube", "level_deferred_shader.h",
     "TextureCube<float4> gEnv0 : register(t6);",
     "Texture2D<float4> gEnv0 : register(t6);",
     "differ from the pinned"),
    ("weathertail", "level_weather_shader.h",
     "float4 tail[11];", "float4 tail[10];",
     "differ from the pinned offsets"),
    ("target", "level_surface_shader.h",
     "uint id : SV_Target0;", "uint id : SV_Target4;",
     "outputs"),
    ("cutout", "level_surface_shader.h",
     "clip(baseTexture.Sample(smp_base, input.texcoord).a - alphaRef);",
     "", "OpKill count"),
    ("discards", "level_deferred_shader.h",
     "        discard;\n", "", "OpKill count"),
    ("pnpart", "level_model_pn_shader.h",
     '[partitioning("pow2")]', '[partitioning("fractional_even")]',
     "exactly one pow2 partitioning"),
    ("pnfactor", "level_model_pn_shader.h",
     "data.edgeFactor[1] = pnFactor;",
     "data.edgeFactor[1] = pnFactor + 0.0f;",
     "exactly four times"),
    ("pncull", "level_model_pn_shader.h",
     "data.edgeFactor[0] = -1.0f;", "data.edgeFactor[0] = 0.0f;",
     "negative cull factors"),
    ("pnrowmajor", "level_model_pn_shader.h",
     "row_major float4x4 pnProjection;", "float4x4 pnProjection;",
     "column major with MatrixStride 16"),
    ("skinpalette", "level_skin_shader.h",
     "float4 current[384];", "float4 current[383];",
     "differ from the pinned offsets"),
    ("sshift", "compile_deferred.py",
     '"-fvk-s-shift", "16", "0"', '"-fvk-s-shift", "15", "0"',
     "differ from the pinned"),
    ("tshift", "compile_deferred.py",
     '"-fvk-t-shift", "4", "0"', '"-fvk-t-shift", "5", "0"',
     "differ from the pinned"),
    ("env13", "compile_deferred.py",
     '"-fspv-target-env=vulkan1.2"', '"-fspv-target-env=vulkan1.3"',
     "must not demote"),
    ("cborder", "level_deferred_shader.h",
     "    float fogDensity;\n    uint sunActive;",
     "    uint sunActive;\n    float fogDensity;",
     "differ from the pinned offsets"),
    ("partmode", "compile_deferred.py",
     'partitioning("integer")', 'partitioning("fractional_even")',
     "execution modes"),
    ("uv28", "compile_deferred.py",
     '"#define LEVEL_SURFACE_UV28 1\\n#define LEVEL_SURFACE_DEFERRED 1\\n"',
     '"#define LEVEL_SURFACE_DEFERRED 1\\n"',
     "inputs"),
    ("o0", "compile_deferred.py",
     '"-Ges", "-O3",', '"-Ges", "-O0",', "differ from the pinned"),
    ("sdrgain", "level_deferred_shader.h",
     "return pow(saturate(c), 0.45454545f);",
     "return pow(c, 0.45454545f);", "drift"),
    ("attfloor", "level_deferred_shader.h",
     "float rsqr = max(rsqrTrue, 0.1f);",
     "float rsqr = max(rsqrTrue, 0.2f);", "drift"),
    ("rowstride", "level_deferred_shader.h",
     "uint base = i * 64u;", "uint base = i * 65u;", "drift"),
    ("cloudspeed", "level_weather_shader.h",
     "pos.xz * 0.7f", "pos.xz * 0.8f", "drift"),
)


def array_bytes(header_text, name):
    start = header_text.index(f"std::uint32_t {name}[] = " + chr(123) + chr(10))
    end = header_text.index(chr(10) + "};", start)
    words = [int(word, 16)
             for word in re.findall(r"0x([0-9a-fA-F]{8})u", header_text[start:end])]
    return b"".join(word.to_bytes(4, "little") for word in words)


def scratch_copy(root, game, include):
    copied = root / "tools" / "renderer_research" / "nativevk" / "game"
    copied_include = root / "ogsr_engine" / "Include"
    copied.mkdir(parents=True)
    copied_include.mkdir(parents=True)
    for name in SCRIPTS:
        shutil.copy(game / name, copied / name)
    for name in HEADERS:
        shutil.copy(include / name, copied_include / name)
    return copied


def verify(built):
    tools = Path(__file__).resolve().parents[1]
    game = tools / "renderer_research" / "nativevk" / "game"
    include = tools.parent / "ogsr_engine" / "Include"
    built_bytes = built.read_bytes()
    header_sha = hashlib.sha256(built_bytes).hexdigest()
    with tempfile.TemporaryDirectory(prefix="ogsr-deferred-verify-") as work:
        root = Path(work)
        header = root / "game_deferred_spv.h"
        copied = scratch_copy(root, game, include)
        command = [sys.executable, "-B", str(copied / "compile_deferred.py"), str(header)]
        subprocess.run(command, check=True)
        if header.read_bytes() != built_bytes:
            raise ValueError("deferred header drift")
        print("PASS deferred SHA-256", header_sha)

        with tempfile.TemporaryDirectory(prefix="ogsr-deferred-second-") as second:
            second_root = Path(second)
            second_copied = scratch_copy(second_root, game, include)
            second_header = second_root / "game_deferred_spv.h"
            subprocess.run([sys.executable, "-B", str(second_copied / "compile_deferred.py"),
                            str(second_header)], check=True)
            if second_header.read_bytes() != built_bytes:
                raise ValueError("deferred build is not deterministic")
        print("PASS deferred deterministic")

        text = header.read_text(encoding="utf-8")
        found = tuple(name for name in ARRAY_ORDER
                      if f"std::uint32_t {name}[] = {{" in text)
        if found != ARRAY_ORDER:
            raise ValueError("deferred header arrays differ from the 22 experiment names in order")
        for left, right in PN_IDENTICAL_PAIRS:
            if array_bytes(text, left) != array_bytes(text, right):
                raise ValueError(f"{left} and {right} are not the byte-identical PN pair")
        print("PASS 22 arrays in experiment order, PN pair byte-identical")

        for name in HEADERS:
            source = (root / "ogsr_engine" / "Include" / name).read_text(encoding="utf-8")
            for line in PINS.get(name, ()):
                if line not in source:
                    raise ValueError(f"{name} lost a pinned line: {line}")
        print("PASS pinned source lines", sum(len(lines) for lines in PINS.values()))

        for label, name, old, new, expected in CONTROLS:
            if name in SCRIPTS:
                target = root / "tools" / "renderer_research" / "nativevk" / "game" / name
            else:
                target = root / "ogsr_engine" / "Include" / name
            original = target.read_text(encoding="utf-8")
            target.write_text(original.replace(old, new), encoding="utf-8")
            header.write_bytes(b"stale")
            run = subprocess.run(command, capture_output=True, text=True)
            if expected == "drift":
                if run.returncode or not header.exists() or header.read_bytes() == built_bytes:
                    raise ValueError(f"{label} drift control was not rejected: "
                                     f"{run.stderr.strip()[:400]}")
                print("REJECT", label, "(byte drift)")
            else:
                if run.returncode and expected in run.stderr and not header.exists():
                    print("REJECT", label)
                else:
                    raise ValueError(f"{label} control was not rejected with "
                                     f"'{expected}': {run.stderr.strip()[:400]}")
            target.write_text(original, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("built_header", type=Path)
    args = parser.parse_args()
    verify(args.built_header)


if __name__ == "__main__":
    main()
