"""Verify the surface shader build with real SDK tools. GLM-5.3-flash (T3 Code), worker N4.2 GLSL.
Tree controls (surface_tree.vert) by GLM-5.3-flash (T3 Code), worker N4.3 GLSL.
The treeprecise control strips the N43Precision hypothesis position
transform (row variables and the instancePosition sink); glslang keeps the
row decorations while the sink stays precise, so both are required to
collapse the transform and hit the pinned exact count.

Runs compile_surface.py (glslangValidator, spirv-val, spirv-dis reflection)
against copies of surface.vert/surface_tree.vert/surface.frag, byte-compares
the fresh header
with the built one to fail closed on a stale header, then corrupts the
sources in sixteen ways (ten static, six tree) that must each be rejected
with its documented reason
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
        tree = root / "surface_tree.vert"
        # compile_surface.py reads its sources from its own directory, so the
        # script is copied next to the copies it must compile.
        script = root / "compile_surface.py"
        shutil.copy(game / "compile_surface.py", script)
        command = [sys.executable, "-B", str(script), str(header)]
        v = (game / "surface.vert").read_text(encoding="utf-8")
        f = (game / "surface.frag").read_text(encoding="utf-8")
        t = (game / "surface_tree.vert").read_text(encoding="utf-8")
        vert.write_text(v, encoding="utf-8")
        frag.write_text(f, encoding="utf-8")
        tree.write_text(t, encoding="utf-8")
        subprocess.run(command, check=True)
        if header.read_bytes() != built.read_bytes():
            raise ValueError("surface header drift")
        print("PASS surface SHA-256", hashlib.sha256(header.read_bytes()).hexdigest())
        for label, vs, fs, ts, reason in [
            ("input", v.replace("layout(location=0) in vec3 position", "layout(location=5) in vec3 position"), f, t,
             "vertex inputs"),
            ("varying", v.replace("layout(location=1) out vec3 objectNormal", "layout(location=3) out vec3 objectNormal"), f, t,
             "vertex outputs"),
            ("target", v, f.replace("layout(location=2) out vec4 displayColor", "layout(location=3) out vec4 displayColor"), t,
             "fragment outputs"),
            ("offset", v.replace("uint visual;", "layout(offset=76) uint visual;"), f, t,
             "differ from the surface contract"),
            ("matrix", v.replace("layout(push_constant)", "layout(push_constant, row_major)"), f, t,
             "column major"),
            ("binding", v, f.replace("binding=1) uniform sampler2D maskTexture", "binding=6) uniform sampler2D maskTexture"), t,
             "differ from expected"),
            ("duplicate", v, f.replace("binding=3) uniform sampler2D detailGTexture", "binding=2) uniform sampler2D detailGTexture"), t,
             "duplicate descriptor binding"),
            ("dimension", v, f.replace("uniform sampler2D baseTexture;", "uniform sampler3D baseTexture;")
                              .replace("texture(baseTexture, uv)", "texture(baseTexture, vec3(uv, 0.0))"), t,
             "not 2D"),
            ("array", v, f.replace("uniform sampler2D detailATexture;", "uniform sampler2D detailA[2];")
                          .replace("texture(detailATexture, detailUv)", "texture(detailA[0], detailUv)"), t,
             "arrayed"),
            ("pushblock", v, f.replace("float alphaRef; } pc;", "float alphaRef; float extra; } pc;"), t,
             "fragment push constant members"),
            ("treeinput", v, f, t.replace("layout(location=3) in vec4 instance0", "layout(location=7) in vec4 instance0"),
             "tree input contract"),
            ("treewidth", v, f, t.replace("layout(location=2) in ivec4 texcoord", "layout(location=2) in ivec2 texcoord"),
             "tree input contract"),
            ("treevarying", v, f, t.replace("layout(location=1) out vec3 objectNormal", "layout(location=3) out vec3 objectNormal"),
             "tree output contract"),
            ("treeprecise", v, f, t.replace("precise float row", "float row")
                                   .replace("precise vec3 instancePosition", "vec3 instancePosition"),
             "NoContraction (precise) decorations, differing from the pinned"),
            ("treepush", v, f, t.replace("float alphaRef; } pc;", "float alphaRef; float extra; } pc;"),
             "treeVertex push constant members"),
            ("treematrix", v, f, t.replace("layout(push_constant)", "layout(push_constant, row_major)"),
             "treeVertex push constant matrix member"),
        ]:
            vert.write_text(vs, encoding="utf-8")
            frag.write_text(fs, encoding="utf-8")
            tree.write_text(ts, encoding="utf-8")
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
