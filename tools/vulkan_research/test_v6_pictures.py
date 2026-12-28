"""v6_pictures.py on the synthetic runs of test_score_v6_rules.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C
Seal hardening: GPT-6.3 Astra (Codex)
"""
import contextlib
import io
import json
import shutil
import unittest
import zlib
from pathlib import Path

import numpy as np

import score_v5 as s
import test_score_v5 as base
import test_score_v6_rules as rules
import test_v6_r4fixed as fixture
import v6_pictures

def pixels(path):
    data = path.read_bytes()
    width, height = int.from_bytes(data[16:20]), int.from_bytes(data[20:24])
    start = data.index(b"IDAT")
    rows = zlib.decompress(data[start + 4:start + 4 + int.from_bytes(data[start - 4:start])])
    return np.frombuffer(rows, np.uint8).reshape(height, 1 + width * 3)[:, 1:].reshape(height, width, 3)


class Pictures(rules.Rules):
    def record(self):
        """A record over real runs for every view and Val: copies of the fixture's R4 and Vulkan runs."""
        self.seal_all()
        runs = {}
        for key in rules.KEYS:
            names = rules.RECORD_RUNS + (("noemissive",) if key == "lamp" else ())
            view = key.split()[0]
            if key == view and s.corrected_frames(json.loads(s.LIMITS.read_text()), view):
                names += (fixture.FIXED,)
            runs[key] = {}
            for name in names:
                run = self.root / "copies" / key.replace(" ", "-") / name
                shutil.copytree(self.root / name, run, dirs_exist_ok=True)
                rules.seal(run, self.launcher)
                runs[key][name] = rules.entry(run)
        record = {"limits_sha256": rules.sha(s.LIMITS), "scorer_sha256": s.digest(),
                  "frames": {key: rules.FOUR for key in rules.KEYS}, "runs": runs}
        path = self.root / "blind.json"
        path.write_text(json.dumps(record))
        return path

    def run_pictures(self, blind):
        with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as err:
            code = v6_pictures.main(["--blind", str(blind), "--out", str(self.root / "png"),
                                     "--limits", str(s.LIMITS)])
        return code, err.getvalue()

    def test_one_picture_per_view_and_frame(self):
        blind = self.record()
        presented = self.root / "copies" / "day" / "vk" / "m" / "f800" / "main.display.presented.raw"
        data = bytearray(presented.read_bytes())
        data[0] += 40  # blue of pixel (0, 0): BGRA
        data[4 * base.N + 2] += 3  # red of pixel (0, 1): not bad
        presented.write_bytes(bytes(data))
        rules.seal(presented.parents[2], self.launcher)
        record = json.loads(blind.read_text())
        record["runs"]["day"]["vk"] = rules.entry(presented.parents[2])
        blind.write_text(json.dumps(record))
        self.assertEqual(self.run_pictures(blind), (0, ""))
        report = json.loads((self.root / "png" / "pictures.json").read_text())
        self.assertEqual(len(report["pictures"]), 6 * 4)
        self.assertEqual([p["bad_pixels"] for p in report["pictures"] if p["bad_pixels"]], [1])
        image = pixels(self.root / "png" / "day-800.png")
        self.assertEqual(image.shape, (base.N, 3 * base.N + 2 * v6_pictures.GAP, 3))
        right = base.N + v6_pictures.GAP  # the Vulkan panel, then the difference
        self.assertEqual(image[0, 0].tolist(), [128, 128, 128])
        self.assertEqual(image[0, right].tolist(), [128, 128, 168])
        self.assertEqual(image[0, 2 * right].tolist(), list(v6_pictures.MARK))
        self.assertEqual(image[1, 2 * right].tolist(), [24, 0, 0])
        self.assertEqual(self.run_pictures(blind)[0], 2)  # the folder is there now

    def test_no_record_no_picture(self):
        blind = self.record()
        record = json.loads(blind.read_text())
        read = []
        self.addCleanup(setattr, v6_pictures, "vk_side", v6_pictures.vk_side)
        v6_pictures.vk_side = lambda *a: read.append(a)

        def refused(word, path=blind):
            code, message = self.run_pictures(path)
            self.assertEqual((code, word in message, read, (self.root / "png").exists()),
                             (2, True, [], False), message)
        refused("none.json", self.root / "none.json")
        for change, word in (({"runs": {}}, "want"), ({"limits_sha256": "x"}, "another limits file"),
                             ({"scorer_sha256": "x"}, "another scorer")):
            blind.write_text(json.dumps({**record, **change}))
            refused(word)
        blind.write_text(json.dumps(record))
        failed = Path(record["runs"]["night"]["sunless"]["path"]) / "failed.txt"
        failed.touch()
        refused("not as sealed")
        failed.unlink()
        path = Path(record["runs"]["lamp"]["vk"]["path"]) / "m" / "f800" / "main.display.presented.raw"
        path.write_bytes(path.read_bytes()[::-1])
        refused("not as sealed")


for name in [n for n in vars(rules.Rules) if n.startswith("test_")]:
    setattr(Pictures, name, None)


class Corrected(fixture.R4Fixed):
    """The corrected frames show both R4 pictures and both differences (Claude Sonnet 5.6)."""
    record, run_pictures = Pictures.record, Pictures.run_pictures

    def test_both_references(self):
        blind = self.record()
        frame = fixture.CORRECTED[0]
        run = self.root / "copies" / "day" / "r4-a"
        presented = run / "dump" / f"f{frame}_pre_present_base_color.raw"
        data = bytearray(presented.read_bytes())
        data[4 * base.N * 56] += 40  # one weapon pixel R4 as shipped has otherwise
        presented.write_bytes(bytes(data))
        rules.seal(run, self.launcher)
        record = json.loads(blind.read_text())
        record["runs"]["day"]["r4-a"] = rules.entry(run)
        blind.write_text(json.dumps(record))
        self.assertEqual(self.run_pictures(blind), (0, ""))
        report = json.loads((self.root / "png" / "pictures.json").read_text())
        rows = {(p["view"], p["frame"]): p for p in report["pictures"]}
        got = rows["day", frame]
        self.assertEqual((got["bad_pixels"], got["bad_pixels_as_shipped"]), (0, 1))  # the weapon pixel is judged
        image = pixels(self.root / "png" / f"day-{frame}.png")
        judged = image[-base.N:, 2 * (base.N + v6_pictures.GAP):]
        self.assertEqual(judged[56, 0].tolist(), [0, 0, 0])
        self.assertNotIn("bad_pixels_as_shipped", rows["day", rules.FOUR[0]])
        self.assertNotIn("bad_pixels_as_shipped", rows["day val", frame])
        height = 2 * (base.N + v6_pictures.LABEL) + v6_pictures.GAP
        self.assertEqual(pixels(self.root / "png" / f"day-{frame}.png").shape,
                         (height, 3 * base.N + 2 * v6_pictures.GAP, 3))


for name in [n for n in dir(fixture.R4Fixed) if n.startswith("test_") and n != "test_both_references"]:
    setattr(Corrected, name, None)

if __name__ == "__main__":
    unittest.main()
