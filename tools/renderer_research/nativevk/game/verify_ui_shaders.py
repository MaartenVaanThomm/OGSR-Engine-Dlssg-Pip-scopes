"""Exercise the actual SDK tools, including stale-output rejection. GPT-6.3 Astra (Codex)."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile


def verify(bin_dir, built):
    src = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        header = root / "ui.h"
        frag = root / "ui.frag"
        vert = root / "ui.vert"
        command = [sys.executable, "-B", src / "ui_shaders.py", "--glslc", bin_dir / "glslc.exe",
                   "--validate", bin_dir / "spirv-val.exe", "--reflect", bin_dir / "spirv-cross.exe",
                   "--vertex", vert, "--fragment", frag, "--out", header]
        v = (src / vert.name).read_text()
        f = (src / frag.name).read_text()
        vert.write_text(v)
        frag.write_text(f)
        subprocess.run(command, check=True)
        if header.read_bytes() != built.read_bytes():
            raise ValueError("embedded header drift")
        print("PASS embedded SHA-256", hashlib.sha256(header.read_bytes()).hexdigest())
        for name, vertex, fragment, reason in [
            ("binding", v, f.replace("binding = 0", "binding = 1"), "fragment binding"),
            ("set", v, f.replace("set = 0", "set = 1"), "fragment binding"),
            ("sampler array", v, f.replace("image;", "image[2];").replace("texture(image,", "texture(image[1],"), "no arrays"),
            ("vertex location", v.replace("location = 2", "location = 3"), f, "vertex inputs"),
            ("varying", v, f.replace("location = 1", "location = 2"), "stage interface"),
            ("target", v, f.replace("location = 0) out", "location = 1) out"), "fragment output"),
            ("push offset", v.replace("vec2 pixelToNdc;", "layout(offset = 8) vec2 pixelToNdc;"), f, "push constants"),
        ]:
            vert.write_text(vertex)
            frag.write_text(fragment)
            header.write_text("stale")
            run = subprocess.run(command, capture_output=True, text=True)
            if not run.returncode or reason not in run.stderr or header.exists():
                raise ValueError(f"{name} control failed: {run.stderr}")
            print("REJECT", name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin", type=Path)
    parser.add_argument("built", type=Path)
    args = parser.parse_args()
    verify(args.bin, args.built)
