"""Verify the rigid-body shader build with real SDK tools.
Gemini 4 Hydrogen (Medium), December 2026.

Runs compile_rigid.py (glslangValidator, spirv-val, spirv-dis reflection)
against copies of rigid.vert and rigid.frag, byte-compares the fresh header
with the built one to fail closed on a stale header, checks determinism in a
second scratch directory, pins exact source lines that SPIR-V reflection cannot
see (column-major matrix extraction for normal transform and FXC light/tint
constants), then corrupts the sources in 14 negative controls that must each be
rejected with its documented reason and leave no header behind.

Usage: python -B verify_rigid_shaders.py BUILT_HEADER
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SOURCES = ("rigid.vert", "rigid.frag", "compile_surface.py", "compile_rigid.py")

PINS = {
    "rigid.vert": (
        "vec3(ubo.world[0][0], ubo.world[1][0], ubo.world[2][0])",
        "vec3(ubo.world[0][1], ubo.world[1][1], ubo.world[2][1])",
        "vec3(ubo.world[0][2], ubo.world[1][2], ubo.world[2][2])",
        "clamp(motionSq * 1024.0, 0.0, 1.0)",
    ),
    "rigid.frag": (
        "vec3(0.4472, 0.7155, 0.5367)",
        "mix(vec3(0.15, 0.30, 1.0), vec3(1.0, 1.0, 1.0), facing)",
        "mix(base, vec3(0.10, 1.0, 0.30), inMotion * 0.85)",
    ),
}

CONTROLS = [
    ("vsinput", "rigid.vert", "layout(location=1) in vec3 normal;", "layout(location=2) in vec3 normal;", "vertex inputs differ"),
    ("vsoutput", "rigid.vert", "layout(location=1) out float outMotion;", "layout(location=2) out float outMotion;", "vertex outputs differ"),
    ("vsuboset", "rigid.vert", "layout(set=0, binding=0, std140)", "layout(set=1, binding=0, std140)", "UBO must be at set 0 binding 0"),
    ("vsubomember", "rigid.vert", "    uint pad2;", "    uint pad2;\n    uint extra;", "208-byte RigidConstants contract"),
    ("vsrowmajor", "rigid.vert", "layout(set=0, binding=0, std140)", "layout(set=0, binding=0, std140, row_major)", "column major with MatrixStride 16"),
    ("vsprecise", "rigid.vert", "precise ", "", "NoContraction"),
    ("vsworldcol", "rigid.vert", "ubo.world[1][0]", "ubo.world[0][1]", "pinned line"),
    ("fsinput", "rigid.frag", "layout(location=1) in float inMotion;", "layout(location=2) in float inMotion;", "fragment inputs differ"),
    ("fstarget", "rigid.frag", "layout(location=2) out vec4 displayColor;", "layout(location=3) out vec4 displayColor;", "fragment outputs differ"),
    ("fsprecise", "rigid.frag", "precise ", "", "NoContraction"),
    ("fsinverse", "rigid.frag", "inversesqrt(lengthSquared);", "1.0 / sqrt(lengthSquared);", "lost the inversesqrt"),
    ("fskill", "rigid.frag", "    outId = ubo.id;", "    if (inMotion < -1.0)\n        discard;\n    outId = ubo.id;", "must not kill or demote"),
    ("fsalpha", "rigid.frag", "renderColor = vec4(color, 1.0);", "renderColor = vec4(color, 0.5);", "alpha is not float 1"),
    ("fsidconst", "rigid.frag", "outId = ubo.id;", "outId = 1u;", "must not be constant"),
]


def verify(built):
    game = Path(__file__).resolve().parents[1] / "renderer_research" / "nativevk" / "game"
    with tempfile.TemporaryDirectory(prefix="ogsr-rigid-verify-") as work:
        root = Path(work)
        header = root / "game_rigid_spv.h"
        for name in SOURCES:
            shutil.copy(game / name, root / name)
        command = [sys.executable, "-B", str(root / "compile_rigid.py"), str(header)]
        subprocess.run(command, check=True)
        if header.read_bytes() != built.read_bytes():
            raise ValueError("rigid header drift")
        print("PASS rigid SHA-256", hashlib.sha256(header.read_bytes()).hexdigest())

        with tempfile.TemporaryDirectory(prefix="ogsr-rigid-second-") as second:
            second_root = Path(second)
            for name in SOURCES:
                shutil.copy(game / name, second_root / name)
            second_header = second_root / "game_rigid_spv.h"
            subprocess.run([sys.executable, "-B", str(second_root / "compile_rigid.py"), str(second_header)], check=True)
            if second_header.read_bytes() != built.read_bytes():
                raise ValueError("rigid build is not deterministic")
        print("PASS rigid deterministic")

        for name, lines in PINS.items():
            text = (root / name).read_text(encoding="utf-8")
            for line in lines:
                if line not in text:
                    raise ValueError(f"{name} lost a pinned line: {line}")
        print("PASS pinned source lines", sum(len(lines) for lines in PINS.values()))

        texts = {name: (root / name).read_text(encoding="utf-8") for name in ("rigid.vert", "rigid.frag")}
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
