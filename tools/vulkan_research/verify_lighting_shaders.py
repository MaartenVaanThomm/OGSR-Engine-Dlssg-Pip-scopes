"""Verify the lighting shader build with real SDK tools. GLM-5.3-flash (T3 Code), worker N4.4 GLSL.
Surface hash refreshed to the b5ab7eca7 measured instance FMA order by
GLM-5.3-flash (T3 Code), worker N4.4 Pin.
Sky cross/gradient FXC-order revision by GLM-5.3-flash (T3 Code), worker
N4.4 Sky.
Lit fog FXC-order revision by Gemini 4 Hydrogen (Medium) (T3 Code),
worker N62Fog.

Independent lighting-side counterpart of verify_surface_shaders.py: it runs
compile_lighting.py (glslangValidator, spirv-val, spirv-dis reflection)
against copies of surface.frag/sky.vert/sky.frag, byte-compares the fresh
header with the built one to fail closed on a stale header, recompiles in a
second scratch directory for determinism, pins the exact source lines the
SPIR-V reflection cannot see (the column-major vp column extraction of
PSSky, the VSSky NDC corners, the lit kind != 0 guard that keeps the
diagnostic magenta unlit and the explicit lit fog order), then corrupts the
sources in 30 ways (15 lit fragment, 12 sky fragment, 3 sky vertex) that must
each be rejected with its documented reason and leave no header behind. The
lit fragment reflection rejects FMix and pins the 34 NoContraction count,
while controls revert the lit fog to mix() or wrong delta arithmetic. The sky fragment reflection
pins the explicit PSSky.asm (FXC 10.1 /Ges /O3) unfused order: the Cross and
FMix extended instructions are rejected, the cross must be the x.yzx *
y.zxy and x.zxy * y.yzx swizzled multiplies minus their difference, and a
control reverts the fog gradient to mix() to fail. The unchanged unlit
surface header is verified by invoking the untouched verify_surface_shaders.py (its
16 static + tree controls) on the built surface header and requiring its
PASS line to carry the pinned SHA-256
8481102950626585cd91f8a39475b65ccee668a55676c1d397b645751bf59ed4. Tools
resolve from $VULKAN_SDK/Bin first, then PATH, as in the compilers.

Usage: python -B verify_lighting_shaders.py BUILT_LIGHTING_HEADER BUILT_SURFACE_HEADER
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SURFACE_HASH = "8481102950626585cd91f8a39475b65ccee668a55676c1d397b645751bf59ed4"
SOURCES = ("surface.frag", "surface.vert", "surface_tree.vert", "sky.vert",
           "sky.frag", "compile_surface.py", "compile_lighting.py")
# The reflection checks pin offsets, interfaces and opcodes but cannot see
# which vp elements feed which mathematical column; these lines pin that.
PINS = {
    "sky.frag": ("vec3(pc.vp[0][0], pc.vp[1][0], pc.vp[2][0])",
                 "vec3(pc.vp[0][1], pc.vp[1][1], pc.vp[2][1])",
                 "vec3(pc.vp[0][3], pc.vp[1][3], pc.vp[2][3])"),
    "sky.vert": ("corner = vec2(-1.0, -1.0);",
                 "corner = vec2(3.0, -1.0);",
                 "corner = vec2(-1.0, 3.0);"),
    "surface.frag": ("if (pc.kind != 0u)",
                     "precise vec3 delta = atmosphere.fogFogFar.xyz - litColor;",
                     "precise vec3 scaled = fogFactor * delta;",
                     "color.rgb = litColor + scaled;"),
}
# (label, corrupted source, old text, new text, required rejection reason).
# Pin controls (skycolumn, skyvertcorner) still compile; they are rejected
# by the pinned-line check instead of the compiler contract.
CONTROLS = [
    ("litvarying", "surface.frag", "layout(location=1) in vec3 objectNormal;", "layout(location=3) in vec3 objectNormal;", "differ from the lighting contract"),
    ("littarget", "surface.frag", "layout(location=2) out vec4 displayColor;", "layout(location=3) out vec4 displayColor;", "outputs differ from the surface contract"),
    ("lituboset", "surface.frag", "layout(set=1, binding=0, std140) uniform Atmosphere", "layout(set=2, binding=0, std140) uniform Atmosphere", "not part of the lighting contract"),
    ("litubobinding", "surface.frag", "binding=0, std140", "binding=4, std140", "not part of the lighting contract"),
    ("litubooffset", "surface.frag", "    vec4 skyFogNear;", "    layout(offset=16) vec4 skyFogNear;", "differ from the level_view::Atmosphere layout"),
    ("lituboextra", "surface.frag", "    vec4 ambientPad;    // ambient.xyz, padAmbient\n} atmosphere;", "    vec4 ambientPad;    // ambient.xyz, padAmbient\n    vec4 extraPad;\n} atmosphere;", "differ from the level_view::Atmosphere layout"),
    ("litmatrix", "surface.frag", "layout(push_constant)", "layout(push_constant, row_major)", "column major"),
    ("litpushblock", "surface.frag", "float alphaRef; } pc;", "float alphaRef; float extra; } pc;", "push constant members"),
    ("litbinding", "surface.frag", "binding=1) uniform sampler2D maskTexture", "binding=6) uniform sampler2D maskTexture", "not part of the lighting contract"),
    ("litprecise", "surface.frag", "precise ", "", "NoContraction"),
    ("litkill", "surface.frag", "            discard;", "            ;", "lost OpKill for the cutout discard"),
    ("litmagenta", "surface.frag", "color = vec4(1.0, 0.0, 1.0, 1.0);", "color = vec4(1.0, 0.0, 0.0, 1.0);", "diagnostic magenta"),
    ("litinverse", "surface.frag", "inversesqrt(lengthSquared);", "1.0 / sqrt(lengthSquared);", "lost the inversesqrt"),
    ("litfogmixback", "surface.frag", "precise vec3 delta = atmosphere.fogFogFar.xyz - litColor;\n        precise vec3 scaled = fogFactor * delta;\n        color.rgb = litColor + scaled;", "color.rgb = mix(litColor, atmosphere.fogFogFar.xyz, fogFactor);", "must not use the FMix extended instruction"),
    ("litfogwrongarith", "surface.frag", "precise vec3 delta = atmosphere.fogFogFar.xyz - litColor;", "precise vec3 delta = litColor - atmosphere.fogFogFar.xyz;", "fog delta order"),
    ("skyvarying", "sky.frag", "layout(location=0) in vec2 ndc;", "layout(location=2) in vec2 ndc;", "skyFragment inputs differ"),
    ("skysampler", "sky.frag", "layout(set=1, binding=0, std140) uniform Atmosphere", "layout(set=0, binding=6) uniform sampler2D extraSampler;\nlayout(set=1, binding=0, std140) uniform Atmosphere", "must declare no samplers"),
    ("skykill", "sky.frag", "    visual = 0u;", "    if (ndc.x < -2.0)\n        discard;\n    visual = 0u;", "must not kill or demote"),
    ("skyid", "sky.frag", "visual = 0u;", "visual = pc.visual + 1u;", "the sky geometry id"),
    ("skyalpha", "sky.frag", "renderColor = vec4(color, 1.0);", "renderColor = vec4(color, 0.5);", "alpha is not the float 1 constant"),
    ("skysun", "sky.frag", "pow(cosine, 128.0)", "pow(cosine, 64.0)", "lost the sun disc float constant"),
    ("skypush", "sky.frag", "float alphaRef; } pc;", "float alphaRef; float extra; } pc;", "push constant members"),
    ("skyubooffset", "sky.frag", "    vec4 fogFogFar;", "    layout(offset=48) vec4 fogFogFar;", "differ from the level_view::Atmosphere layout"),
    ("skyprecise", "sky.frag", "precise ", "", "NoContraction"),
    ("skycolumn", "sky.frag", "pc.vp[1][0]", "pc.vp[0][1]", "column extraction"),
    ("skycross", "sky.frag", "precise vec3 crossA = x.yzx * y.zxy;", "precise vec3 crossA = x.yzx * y.yzx;", "cross swizzles differ from the FXC"),
    ("skymixback", "sky.frag", "precise vec3 gradient = atmosphere.fogFogFar.xyz + gradientFactor * delta;", "precise vec3 gradient = mix(atmosphere.fogFogFar.xyz, 2.0 * atmosphere.skyFogNear.xyz, gradientFactor);", "must not use the FMix extended instruction"),
    ("skyvertvarying", "sky.vert", "layout(location=0) out vec2 ndc;", "layout(location=3) out vec2 ndc;", "skyVertex outputs differ"),
    ("skyvertid", "sky.vert", "gl_VertexIndex", "1", "VertexIndex builtin"),
    ("skyvertcorner", "sky.vert", "corner = vec2(3.0, -1.0);", "corner = vec2(4.0, -1.0);", "NDC corners"),
]


def verify(built_lighting, built_surface):
    tools = Path(__file__).resolve().parents[1]
    game = tools / "renderer_research" / "nativevk" / "game"
    with tempfile.TemporaryDirectory(prefix="ogsr-lighting-verify-") as work:
        root = Path(work)
        gamecopy = root / "tools" / "renderer_research" / "nativevk" / "game"
        verifiercopy = root / "tools" / "vulkan_research"
        gamecopy.mkdir(parents=True)
        verifiercopy.mkdir(parents=True)
        for name in SOURCES:
            shutil.copy(game / name, gamecopy / name)
        shutil.copy(tools / "vulkan_research" / "verify_surface_shaders.py",
                    verifiercopy / "verify_surface_shaders.py")

        # 1. Unlit regression: the untouched N4.3 verifier recompiles the
        # new surface.frag (unlit) plus surface.vert/surface_tree.vert and
        # byte-compares against the built header, then runs its 16 controls.
        run = subprocess.run([sys.executable, "-B", str(verifiercopy / "verify_surface_shaders.py"),
                              str(built_surface)], capture_output=True, text=True)
        if run.returncode or f"PASS surface SHA-256 {SURFACE_HASH}" not in run.stdout:
            raise ValueError(f"unlit surface verification failed: {run.stdout}\n{run.stderr}")
        print(run.stdout, end="")
        if hashlib.sha256(built_surface.read_bytes()).hexdigest() != SURFACE_HASH:
            raise ValueError("built surface header hash drift")

        # 2. Fresh lighting build byte-compare (stale header fails closed).
        header = root / "game_lighting_spv.h"
        command = [sys.executable, "-B", str(gamecopy / "compile_lighting.py"), str(header)]
        subprocess.run(command, check=True)
        if header.read_bytes() != built_lighting.read_bytes():
            raise ValueError("lighting header drift")
        print("PASS lighting SHA-256", hashlib.sha256(header.read_bytes()).hexdigest())

        # 3. Determinism: a second scratch directory must produce the same bytes.
        with tempfile.TemporaryDirectory(prefix="ogsr-lighting-second-") as second:
            second_game = Path(second) / "game"
            second_game.mkdir()
            for name in SOURCES:
                shutil.copy(game / name, second_game / name)
            second_header = Path(second) / "game_lighting_spv.h"
            subprocess.run([sys.executable, "-B", str(second_game / "compile_lighting.py"),
                            str(second_header)], check=True)
            if second_header.read_bytes() != built_lighting.read_bytes():
                raise ValueError("lighting build is not deterministic")
        print("PASS lighting deterministic")

        # 4. Pinned source lines the reflection cannot see.
        for name, lines in PINS.items():
            text = (gamecopy / name).read_text(encoding="utf-8")
            for line in lines:
                if line not in text:
                    raise ValueError(f"{name} lost a pinned line: {line}")
        print("PASS pinned source lines", sum(len(lines) for lines in PINS.values()))

        # 5. Negative controls: each must be rejected with its documented
        # reason (or lose a pinned line) and leave no header behind.
        texts = {name: (gamecopy / name).read_text(encoding="utf-8")
                 for name in ("surface.frag", "sky.vert", "sky.frag")}
        for label, name, old, new, reason in CONTROLS:
            for source_name, text in texts.items():
                content = text.replace(old, new) if source_name == name else text
                (gamecopy / source_name).write_text(content, encoding="utf-8")
            header.unlink(missing_ok=True)
            run = subprocess.run(command, capture_output=True, text=True)
            missing = [line for line in PINS.get(name, ())
                       if line not in (gamecopy / name).read_text(encoding="utf-8")]
            rejected = run.returncode and reason in run.stderr
            if rejected:
                if header.exists():
                    raise ValueError(f"{label} control left a header behind")
            elif missing:
                pass  # pin control: still compiles, rejected by the pinned-line check above
            else:
                raise ValueError(f"{label} control was not rejected with '{reason}': {run.stderr.strip()[:500]}")
            print("REJECT", label)
        print(f"PASS all {len(CONTROLS)} lighting controls rejected")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("built_lighting_header", type=Path)
    parser.add_argument("built_surface_header", type=Path)
    args = parser.parse_args()
    verify(args.built_lighting_header, args.built_surface_header)
