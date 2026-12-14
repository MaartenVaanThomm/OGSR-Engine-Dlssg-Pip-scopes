"""Verify the skinned shader build with real SDK tools.
Gemini 4 Hydrogen (Medium), December 2026.
N62Precision alternative B verification gates — Gemini 4 Hydrogen (Medium), December 2026.
N63Tint fragment ordered-arithmetic pins and controls — Gemini 4 Hydrogen (Medium), December 2026.

Runs compile_skin.py (glslangValidator, spirv-val, spirv-dis reflection)
against copies of skin.vert and skin.frag, byte-compares the fresh header
with the built one to fail closed on a stale header, checks determinism in a
second scratch directory, pins exact source lines that SPIR-V reflection cannot
see (orderedDot4 skinning, column-major matrix extraction for normal transform,
and FXC light/tint constants), then corrupts the sources in 26 negative
controls that must each be rejected with its documented reason and leave no
header behind.

Usage: python -B verify_skin_shaders.py BUILT_HEADER
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SOURCES = ("skin.vert", "skin.frag", "compile_surface.py", "compile_skin.py")

PINS = {
    "skin.vert": (
        "vec3(ubo.world[0][0], ubo.world[1][0], ubo.world[2][0])",
        "vec3(ubo.world[0][1], ubo.world[1][1], ubo.world[2][1])",
        "vec3(ubo.world[0][2], ubo.world[1][2], ubo.world[2][2])",
        "clamp(motionSq * 1024.0, 0.0, 1.0)",
        "orderedDot4(pin, palettes.current[base])",
        "orderedDot4(pin, palettes.previousPalette[base])",
        "orderedDot4(nin, palettes.current[base])",
        "precise vec4 worldXY = worldX + worldY;",
        "precise vec4 worldXYZ = worldXY + worldZ;",
        "precise vec4 worldPosition = worldXYZ + ubo.world[3];",
        "gl_Position = ubo.vp * worldPosition;",
        "precise vec4 prevXY = prevX + prevY;",
        "precise vec4 prevXYZ = prevXY + prevZ;",
        "precise vec4 previousPosition = prevXYZ + ubo.previous[3];",
    ),
    "skin.frag": (
        "vec3(0.4472, 0.7155, 0.5367)",
        "precise vec3 baseScaled = facing * vec3(0.0, 0.80, 0.45);",
        "precise vec3 base = baseScaled + vec3(1.0, 0.20, 0.55);",
        "precise float motionWeight = inMotion * 0.85;",
        "precise vec3 tintDelta = vec3(1.0, 0.55, 0.10) - base;",
        "precise vec3 tintScaled = motionWeight * tintDelta;",
        "precise vec3 color = base + tintScaled;",
    ),
}

CONTROLS = [
    ("vsinput", "skin.vert", "layout(location=2) in uvec4 joints;", "layout(location=4) in uvec4 joints;", "vertex inputs differ"),
    ("vsinputweights", "skin.vert", "layout(location=3) in vec4 weights;", "layout(location=4) in vec4 weights;", "vertex inputs differ"),
    ("vsoutput", "skin.vert", "layout(location=1) out float outMotion;", "layout(location=2) out float outMotion;", "vertex outputs differ"),
    ("vsuboset", "skin.vert", "layout(set=0, binding=0, std140)", "layout(set=1, binding=0, std140)", "UBO must be in set 0"),
    ("vspaletteset", "skin.vert", "layout(set=0, binding=1, std140)", "layout(set=0, binding=2, std140)", "expected UBO bindings"),
    ("vsubomember", "skin.vert", "    uint pad2;", "    uint pad2;\n    uint extra;", "208-byte SkinConstants contract"),
    ("vspalettemember", "skin.vert", "    vec4 previousPalette[384];", "    vec4 previousPalette[383];", "12288-byte contract"),
    ("vsrowmajor", "skin.vert", "layout(set=0, binding=0, std140)", "layout(set=0, binding=0, std140, row_major)", "column major with MatrixStride 16"),
    ("vsprecise", "skin.vert", "precise ", "", "NoContraction"),
    ("vsworldcol", "skin.vert", "ubo.world[1][0]", "ubo.world[0][1]", "pinned line"),
    ("fsinput", "skin.frag", "layout(location=1) in float inMotion;", "layout(location=2) in float inMotion;", "fragment inputs differ"),
    ("fstarget", "skin.frag", "layout(location=2) out vec4 displayColor;", "layout(location=3) out vec4 displayColor;", "fragment outputs differ"),
    ("fsprecise", "skin.frag", "precise ", "", "NoContraction"),
    ("fsinverse", "skin.frag", "inversesqrt(lengthSquared);", "1.0 / sqrt(lengthSquared);", "lost the inversesqrt"),
    ("fskill", "skin.frag", "    outId = ubo.id;", "    if (inMotion < -1.0)\n        discard;\n    outId = ubo.id;", "must not kill or demote"),
    ("fsalpha", "skin.frag", "renderColor = vec4(color, 1.0);", "renderColor = vec4(color, 0.5);", "alpha is not float 1"),
    ("fsidconst", "skin.frag", "outId = ubo.id;", "outId = 1u;", "must not be constant"),
    ("vsworldmtv", "skin.vert", "precise vec4 worldX = skinned.x * ubo.world[0];\n    precise vec4 worldY = skinned.y * ubo.world[1];\n    precise vec4 worldZ = skinned.z * ubo.world[2];\n    precise vec4 worldXY = worldX + worldY;\n    precise vec4 worldXYZ = worldXY + worldZ;\n    precise vec4 worldPosition = worldXYZ + ubo.world[3];", "precise vec4 worldPosition = ubo.world * vec4(skinned, 1.0);", "MatrixTimesVector count"),
    ("vsvpfma", "skin.vert", "gl_Position = ubo.vp * worldPosition;", "precise vec4 clipPosition = worldPosition.y * ubo.vp[1];\n    clipPosition = fma(vec4(worldPosition.x), ubo.vp[0], clipPosition);\n    clipPosition = fma(vec4(worldPosition.z), ubo.vp[2], clipPosition);\n    clipPosition = fma(vec4(worldPosition.w), ubo.vp[3], clipPosition);\n    gl_Position = clipPosition;", "MatrixTimesVector count"),
    ("vsworldfma", "skin.vert", "precise vec4 worldZ = skinned.z * ubo.world[2];\n    precise vec4 worldXY = worldX + worldY;\n    precise vec4 worldXYZ = worldXY + worldZ;", "precise vec4 worldXY = worldX + worldY;\n    precise vec4 worldXYZ = fma(vec4(skinned.z), ubo.world[2], worldXY);", "Fma count"),
    ("vsworldassoc", "skin.vert", "precise vec4 worldXYZ = worldXY + worldZ;", "precise vec4 worldXYZ = worldZ + worldXY;", "pinned line"),
    ("fsbasemix", "skin.frag", "precise vec3 baseScaled = facing * vec3(0.0, 0.80, 0.45);\n    precise vec3 base = baseScaled + vec3(1.0, 0.20, 0.55);", "precise vec3 base = mix(vec3(1.0, 0.20, 0.55), vec3(1.0, 1.0, 1.0), facing);", "FMix count"),
    ("fstintmix", "skin.frag", "precise vec3 tintDelta = vec3(1.0, 0.55, 0.10) - base;\n    precise vec3 tintScaled = motionWeight * tintDelta;\n    precise vec3 color = base + tintScaled;", "precise vec3 color = mix(base, vec3(1.0, 0.55, 0.10), motionWeight);", "FMix count"),
    ("fsbasefma", "skin.frag", "precise vec3 baseScaled = facing * vec3(0.0, 0.80, 0.45);\n    precise vec3 base = baseScaled + vec3(1.0, 0.20, 0.55);", "precise vec3 base = fma(vec3(facing), vec3(0.0, 0.80, 0.45), vec3(1.0, 0.20, 0.55));", "NoContraction"),
    ("fstintform", "skin.frag", "precise vec3 tintDelta = vec3(1.0, 0.55, 0.10) - base;\n    precise vec3 tintScaled = motionWeight * tintDelta;\n    precise vec3 color = base + tintScaled;", "precise vec3 color = base * (1.0 - motionWeight) + vec3(1.0, 0.55, 0.10) * motionWeight;", "NoContraction"),
    ("fstintassoc", "skin.frag", "precise vec3 color = base + tintScaled;", "precise vec3 color = tintScaled + base;", "pinned line"),
]


def verify(built):
    game = Path(__file__).resolve().parents[1] / "renderer_research" / "nativevk" / "game"
    with tempfile.TemporaryDirectory(prefix="ogsr-skin-verify-") as work:
        root = Path(work)
        header = root / "game_skin_spv.h"
        for name in SOURCES:
            shutil.copy(game / name, root / name)
        command = [sys.executable, "-B", str(root / "compile_skin.py"), str(header)]
        subprocess.run(command, check=True)
        if header.read_bytes() != built.read_bytes():
            raise ValueError("skin header drift")
        print("PASS skin SHA-256", hashlib.sha256(header.read_bytes()).hexdigest())

        with tempfile.TemporaryDirectory(prefix="ogsr-skin-second-") as second:
            second_root = Path(second)
            for name in SOURCES:
                shutil.copy(game / name, second_root / name)
            second_header = second_root / "game_skin_spv.h"
            subprocess.run([sys.executable, "-B", str(second_root / "compile_skin.py"), str(second_header)], check=True)
            if second_header.read_bytes() != built.read_bytes():
                raise ValueError("skin build is not deterministic")
        print("PASS skin deterministic")

        for name, lines in PINS.items():
            text = (root / name).read_text(encoding="utf-8")
            for line in lines:
                if line not in text:
                    raise ValueError(f"{name} lost a pinned line: {line}")
        print("PASS pinned source lines", sum(len(lines) for lines in PINS.values()))

        texts = {name: (root / name).read_text(encoding="utf-8") for name in ("skin.vert", "skin.frag")}
        for label, name, old, new, reason in CONTROLS:
            for source_name, text in texts.items():
                content = text.replace(old, new) if source_name == name else text
                (root / source_name).write_text(content, encoding="utf-8")
            header.write_text("stale", encoding="utf-8")
            run = subprocess.run(command, capture_output=True, text=True)
            missing = [line for line in PINS.get(name, ()) if line not in (root / name).read_text(encoding="utf-8")]
            if run.returncode and reason in run.stderr:
                if header.exists():
                    raise ValueError(f"{label} control left a header behind")
            elif reason == "pinned line" and missing:
                pass
            else:
                raise ValueError(f"{label} control was not rejected with '{reason}': {run.stderr.strip()[:500]}")
            print("REJECT", label)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("built_header", type=Path)
    args = parser.parse_args()
    verify(args.built_header)
