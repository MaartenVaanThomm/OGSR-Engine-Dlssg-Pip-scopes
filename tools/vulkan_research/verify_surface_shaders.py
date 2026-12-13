"""Verify the surface shader build with real SDK tools. GLM-5.3-flash (T3 Code), worker N4.2 GLSL.

Runs compile_surface.py (glslangValidator, spirv-val, spirv-dis reflection)
against copies of surface.vert/surface.frag, byte-compares the fresh header
with the built one to fail closed on a stale header, then corrupts the
sources in ten ways that must each be rejected with its documented reason
and leave no header behind. Tools resolve from $VULKAN_SDK/Bin first, then
PATH, as in compile_surface.py.

Usage: python -B verify_surface_shaders.py BUILT_HEADER
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


def verify(built):
    game = Path(__file__).resolve().parents[1] / "renderer_research" / "nativevk" / "game"
    with tempfile.TemporaryDirectory(prefix="ogsr-surface-verify-") as work:
        root = Path(work)
        header, vert, frag = root / "game_surface_spv.h", root / "surface.vert", root / "surface.frag"
        # compile_surface.py reads its sources from its own directory, so the
        # script is copied next to the copies it must compile.
        script = root / "compile_surface.py"
        shutil.copy(game / "compile_surface.py", script)
        command = [sys.executable, "-B", str(script), str(header)]
        v = (game / "surface.vert").read_text(encoding="utf-8")
        f = (game / "surface.frag").read_text(encoding="utf-8")
        vert.write_text(v, encoding="utf-8")
        frag.write_text(f, encoding="utf-8")
        subprocess.run(command, check=True)
        if header.read_bytes() != built.read_bytes():
            raise ValueError("surface header drift")
        print("PASS surface SHA-256", hashlib.sha256(header.read_bytes()).hexdigest())
        for label, vs, fs, reason in [
            ("input", v.replace("layout(location=0) in vec3 position", "layout(location=5) in vec3 position"), f,
             "vertex inputs"),
            ("varying", v.replace("layout(location=1) out vec3 objectNormal", "layout(location=3) out vec3 objectNormal"), f,
             "vertex outputs"),
            ("target", v, f.replace("layout(location=2) out vec4 displayColor", "layout(location=3) out vec4 displayColor"),
             "fragment outputs"),
            ("offset", v.replace("uint visual;", "layout(offset=76) uint visual;"), f,
             "differ from the surface contract"),
            ("matrix", v.replace("layout(push_constant)", "layout(push_constant, row_major)"), f,
             "column major"),
            ("binding", v, f.replace("binding=1) uniform sampler2D maskTexture", "binding=6) uniform sampler2D maskTexture"),
             "differ from expected"),
            ("duplicate", v, f.replace("binding=3) uniform sampler2D detailGTexture", "binding=2) uniform sampler2D detailGTexture"),
             "duplicate descriptor binding"),
            ("dimension", v, f.replace("uniform sampler2D baseTexture;", "uniform sampler3D baseTexture;")
                              .replace("texture(baseTexture, uv)", "texture(baseTexture, vec3(uv, 0.0))"),
             "not 2D"),
            ("array", v, f.replace("uniform sampler2D detailATexture;", "uniform sampler2D detailA[2];")
                          .replace("texture(detailATexture, detailUv)", "texture(detailA[0], detailUv)"),
             "arrayed"),
            ("pushblock", v, f.replace("float alphaRef; } pc;", "float alphaRef; float extra; } pc;"),
             "fragment push constant members"),
        ]:
            vert.write_text(vs, encoding="utf-8")
            frag.write_text(fs, encoding="utf-8")
            header.write_text("stale", encoding="utf-8")
            run = subprocess.run(command, capture_output=True, text=True)
            if not run.returncode or reason not in run.stderr or header.exists():
                raise ValueError(f"{label} control failed: {run.stderr}")
            print("REJECT", label)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("built_header", type=Path)
    args = parser.parse_args()
    verify(args.built_header)
