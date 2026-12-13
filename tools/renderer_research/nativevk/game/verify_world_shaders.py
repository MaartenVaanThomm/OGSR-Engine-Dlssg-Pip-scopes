"""Verify the world pipeline layout with actual SDK tools. GPT-6.3 Astra (Codex)."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile


def verify(sdk, built):
    src = Path(__file__).parent.resolve()
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        header, vert, frag = root / "world.h", root / "world.vert", root / "world.frag"
        command = [sys.executable, "-B", src / "ui_shaders.py", "--world", "--glslc", sdk / "glslc.exe",
                   "--validate", sdk / "spirv-val.exe", "--reflect", sdk / "spirv-cross.exe",
                   "--vertex", vert, "--fragment", frag, "--out", header]
        v = (src / vert.name).read_text()
        f = (src / frag.name).read_text()
        vert.write_text(v)
        frag.write_text(f)
        subprocess.run(command, check=True)
        if header.read_bytes() != built.read_bytes():
            raise ValueError("world header drift")
        print("PASS world SHA-256", hashlib.sha256(header.read_bytes()).hexdigest())
        for label, vs, fs, reason in [
            ("input", v.replace("location=0", "location=1", 1), f, "float3 position"),
            ("varying", v, f.replace("location=0) flat", "location=1) flat"), "identity interface"),
            ("target", v, f.replace("location=2", "location=3"), "diagnostic attachments"),
            ("matrix", v.replace("push_constant", "push_constant, row_major"), f, "push constants"),
            ("offset", v.replace("uint visual;", "layout(offset=80) uint visual;"), f, "push constants"),
        ]:
            vert.write_text(vs)
            frag.write_text(fs)
            header.write_text("stale")
            run = subprocess.run(command, capture_output=True, text=True)
            if not run.returncode or reason not in run.stderr or header.exists():
                raise ValueError(f"{label} control failed: {run.stderr}")
            print("REJECT", label)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sdk_bin", type=Path)
    parser.add_argument("built_header", type=Path)
    args = parser.parse_args()
    verify(args.sdk_bin, args.built_header)
