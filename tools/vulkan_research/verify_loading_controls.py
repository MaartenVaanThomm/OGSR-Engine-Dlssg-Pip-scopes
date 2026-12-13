"""Replay Cordon N2 negative controls offline, excluding private data from Git. GPT-6.3 Astra (Codex)."""
import argparse
from pathlib import Path
import re
import shutil
import tempfile

from check_loading import check


def verify(folder):
    check(folder)
    source = (folder / "game.log").read_bytes()
    with tempfile.TemporaryDirectory() as work:
        dst = Path(work)
        shutil.copyfile(folder / "run.json", dst / "run.json")
        for field, replacement, expected in [
            ("slotsOutstandingHighWater", 1, "frame slot"),
            ("fenceProtectedReuses", 0, "frame slot"),
            ("vertexUploadBytes", 0, "mapped vertex"),
            ("descriptors", 0, "descriptor"),
            ("texturesDestroyed", 0, "texture lifetime"),
            ("fontGlyphQuads", 0, "UI coverage"),
            ("validationErrors", 1, "validation"),
            ("level", "unknown", "unordered"),
        ]:
            pattern = rb"\b" + field.encode() + (rb"=l01_escape\b" if field == "level" else rb"=\d+\b")
            lines = source.splitlines(keepends=True)
            indices = [i for i, line in enumerate(lines) if
                       (b"teardown " in line or b"R5VK level_Load " in line) and re.search(pattern, line)]
            index, = indices
            lines[index] = re.sub(pattern, f"{field}={replacement}".encode(), lines[index])
            (dst / "game.log").write_bytes(b"".join(lines))
            try:
                check(dst)
            except ValueError as exc:
                if expected not in str(exc):
                    raise
                print("REJECT", field)
            else:
                raise ValueError(f"{field} corruption accepted")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    verify(parser.parse_args().folder)
