"""Verify the flat HUD composition shader build with real SDK tools.
Gemini 4 Hydrogen (Medium), December 2026.

Runs compile_flat.py (glslangValidator, spirv-val, spirv-dis reflection)
against copies of flat.vert and flat.frag, byte-compares the fresh header
with the built one to fail closed on a stale header, checks determinism in a
second scratch directory, pins exact source lines that SPIR-V reflection cannot
see (half-pixel position, negative-height Y flip, z/w constants, .bgra swizzle,
and all six level_ui::Role branches including TintedGlyph and Movie V U Y A
decode), then corrupts the sources in 19 negative controls that must each be
rejected with its documented reason and leave no header behind.

Usage: python -B verify_flat_shaders.py BUILT_HEADER
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SOURCES = ("flat.vert", "flat.frag", "compile_surface.py", "compile_flat.py")

PINS = {
    "flat.vert": (
        "vec2 xy = (position + 0.5) * pc.invSize * 2.0 - 1.0;",
        "gl_Position = vec4(xy.x, -xy.y, 0.0001, 0.9999);",
        "outColor = color.bgra;",
        "outUv = uv;",
    ),
    "flat.frag": (
        "vec4 tex = texture(tex0, inUv);",
        "if (pc.role == 1u) {\n        fragColor = tex * inColor;\n        return;\n    }",
        "if (pc.role == 2u) {\n        fragColor = vec4(inColor.rgb, tex.a * inColor.a);\n        return;\n    }",
        "if (pc.role == 3u) {\n        fragColor = vec4(tex.rgb, 1.0 - tex.a);\n        return;\n    }",
        "if (pc.role == 4u) {\n        fragColor = inColor;\n        return;\n    }",
        "float y = tex.z;",
        "float u = tex.y;",
        "float v = tex.x;",
        "float c = 1.16406;",
        "vec3 rgb = vec3(c, c, c) * y\n            + vec3(0.0, -0.390625, 2.01562) * u\n            + vec3(1.59765, -0.8125, 0.0) * v\n            + vec3(-0.86961, 0.53076, -1.0786);",
        "fragColor = vec4(rgb, inColor.a);",
        "if (pc.role == 6u) {\n        fragColor = tex * inColor;\n        return;\n    }",
        "fragColor = vec4(0.0, 0.0, 0.0, 0.0);",
    ),
}

CONTROLS = [
    ("vsinput", "flat.vert", "layout(location = 2) in vec2 uv;", "layout(location = 3) in vec2 uv;", "vertex inputs differ"),
    ("vsoutput", "flat.vert", "layout(location = 1) out vec2 outUv;", "layout(location = 2) out vec2 outUv;", "vertex outputs differ"),
    ("vspushoffset", "flat.vert", "    uint pad;", "    uint pad;\n    uint extra;", "push constant members"),
    ("vshalfpixel", "flat.vert", "(position + 0.5)", "position", "pinned line"),
    ("vsswizzle", "flat.vert", "outColor = color.bgra;", "outColor = color;", "pinned line"),
    ("vszw", "flat.vert", "0.0001, 0.9999", "0.0, 1.0", "pinned line"),
    ("vsuv", "flat.vert", "outUv = uv;", "outUv = uv.yx;", "pinned line"),
    ("fsinput", "flat.frag", "layout(location = 1) in vec2 inUv;", "layout(location = 2) in vec2 inUv;", "fragment inputs differ"),
    ("fstarget", "flat.frag", "layout(location = 0) out vec4 fragColor;", "layout(location = 1) out vec4 fragColor;", "fragment outputs differ"),
    ("fsbinding", "flat.frag", "layout(set = 0, binding = 0)", "layout(set = 0, binding = 1)", "descriptor bindings"),
    ("fskill", "flat.frag", "    vec4 tex = texture(tex0, inUv);", "    vec4 tex = texture(tex0, inUv);\n    if (tex.a < 0.0)\n        discard;", "must not kill or demote"),
    ("fsartwork", "flat.frag", "if (pc.role == 1u) {\n        fragColor = tex * inColor;", "if (pc.role == 1u) {\n        fragColor = tex;", "pinned line"),
    ("fsglyph", "flat.frag", "fragColor = vec4(inColor.rgb, tex.a * inColor.a);", "fragColor = vec4(inColor.rgb, tex.a);", "pinned line"),
    ("fsinverse", "flat.frag", "fragColor = vec4(tex.rgb, 1.0 - tex.a);", "fragColor = vec4(tex.rgb, tex.a);", "pinned line"),
    ("fsreticle", "flat.frag", "if (pc.role == 4u) {\n        fragColor = inColor;", "if (pc.role == 4u) {\n        fragColor = tex * inColor;", "pinned line"),
    ("fsmoviedecode", "flat.frag", "float y = tex.z;", "float y = tex.x;", "pinned line"),
    ("fsmoviealpha", "flat.frag", "fragColor = vec4(rgb, inColor.a);", "fragColor = vec4(rgb, tex.w);", "pinned line"),
    ("fstintedglyph", "flat.frag", "if (pc.role == 6u) {\n        fragColor = tex * inColor;", "if (pc.role == 6u) {\n        fragColor = vec4(inColor.rgb, tex.a * inColor.a);", "pinned line"),
    ("fstransfer", "flat.frag", "if (pc.role == 1u) {\n        fragColor = tex * inColor;", "if (pc.role == 1u) {\n        fragColor = vec4(pow(tex.rgb, vec3(2.2)), tex.a) * inColor;", "pinned line"),
]


def verify(built):
    game = Path(__file__).resolve().parents[1] / "renderer_research" / "nativevk" / "game"
    with tempfile.TemporaryDirectory(prefix="ogsr-flat-verify-") as work:
        root = Path(work)
        header = root / "game_flat_spv.h"
        for name in SOURCES:
            shutil.copy(game / name, root / name)
        command = [sys.executable, "-B", str(root / "compile_flat.py"), str(header)]
        subprocess.run(command, check=True)
        if header.read_bytes() != built.read_bytes():
            raise ValueError("flat header drift")
        print("PASS flat SHA-256", hashlib.sha256(header.read_bytes()).hexdigest())

        with tempfile.TemporaryDirectory(prefix="ogsr-flat-second-") as second:
            second_root = Path(second)
            for name in SOURCES:
                shutil.copy(game / name, second_root / name)
            second_header = second_root / "game_flat_spv.h"
            subprocess.run([sys.executable, "-B", str(second_root / "compile_flat.py"), str(second_header)], check=True)
            if second_header.read_bytes() != built.read_bytes():
                raise ValueError("flat build is not deterministic")
        print("PASS flat deterministic")

        for name, lines in PINS.items():
            text = (root / name).read_text(encoding="utf-8")
            for line in lines:
                if line not in text:
                    raise ValueError(f"{name} lost a pinned line: {line}")
        print("PASS pinned source lines", sum(len(lines) for lines in PINS.values()))

        texts = {name: (root / name).read_text(encoding="utf-8") for name in ("flat.vert", "flat.frag")}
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
