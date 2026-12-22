"""N8 M2 2E offline UI checker. Author: Claude Sonnet 5.6 (worker E).

Compares R4 and R5 window captures (run-ui.ps1 folders) and the R5 LEVELUI rows.
Exit 0 pass, 1 fail, 2 inconclusive.

  python uicheck.py SPEC.json SCENARIO R4_DIR R5_DIR [--negative] [--expect NAME,...]

--negative: judge a -r5_ui_* run on its pixels and rows alone (it must FAIL).
--expect: the failure must come from one of these check names (prefix);
otherwise exit 3 (negative not proven).
"""
import json
import re
import sys
from pathlib import Path

from PIL import Image, ImageChops

ROW = re.compile(r"\bLEVELUI (\d+) (game|menu) \d+ \d+ (\d+) [0-9a-f]{16} (\d+) [0-9a-f]{16} [01]\b")
LOAD = re.compile(r"\bLEVELUILOAD (\d+)\b")


def check_log(text, expect_load=False, min_menu=0, min_game=0, negative=False):
    errors = []
    if "LEVELUI error" in text:
        errors.append("LEVELUI error in log")
    if "R5UINEG" in text and not negative:
        errors.append("negative switch active (R5UINEG)")
    rows = {int(m[1]): (m[2], int(m[3]), int(m[4])) for m in ROW.finditer(text)}
    if not rows:
        return errors + ["no LEVELUI rows"]
    if any(draws != issued for _, draws, issued in rows.values()):
        errors.append("issued differs from captured")
    for kind, need in (("menu", min_menu), ("game", min_game)):
        have = sum(1 for k, draws, _ in rows.values() if k == kind and draws)
        if have < need:
            errors.append(f"{kind} frames with draws: {have} < {need}")
    if expect_load:
        loads = [int(m[1]) for m in LOAD.finditer(text)]
        if not any(rows.get(dev, ("", 0, 0))[1] for dev in loads):
            errors.append("no loading frame with draws")
    return errors


def crop(image, box):
    w, h = image.size
    x, y, cw, ch = box
    return image.crop((round(x * w), round(y * h), round((x + cw) * w), round((y + ch) * h)))


def differing(a, b, level=32):
    """Fraction of pixels whose largest channel difference exceeds level."""
    if a.size != b.size:
        return 1.0
    r, g, b_ = ImageChops.difference(a, b).split()
    top = ImageChops.lighter(ImageChops.lighter(r, g), b_)
    return sum(top.histogram()[level + 1:]) / (a.size[0] * a.size[1])


def lit(image, level=24):
    return sum(image.convert("L").histogram()[level + 1:]) / (image.size[0] * image.size[1])


def load(folder, shot):
    path = Path(folder) / f"{shot}.png"
    return Image.open(path).convert("RGB") if path.is_file() else None


def check_scenario(spec, r4, r5):
    """Returns (failures, inconclusive)."""
    failures, unknown = [], []
    for item in spec.get("crops", []):
        refs = [i for i in (load(r4, s) for s in item["r4"]) if i]
        if not refs:
            unknown.append(f"{item['name']}: no R4 capture")
            continue
        for shot in item["r5"]:
            image = load(r5, shot)
            if image is None:
                failures.append(f"{item['name']}: missing R5 {shot}")
                continue
            part = crop(image, item["box"])
            # Loading and menu phases drift with wall clock: take the closest R4 shot.
            best = min(((differing(crop(ref, item["box"]), part, item.get("level", 32)), ref) for ref in refs), key=lambda p: p[0])
            expected = lit(crop(best[1], item["box"]))
            if expected > 0.02 and lit(part) < 0.25 * expected:
                failures.append(f"{item['name']} {shot}: blank substitute")
            elif best[0] > item["max"]:
                failures.append(f"{item['name']} {shot}: {best[0]:.3f} of pixels differ (max {item['max']})")
    for item in spec.get("moving", []):
        shots = [(load(folder, s), folder) for folder in (r4, r5) for s in item["shots"]]
        if any(i is None for i, _ in shots):
            unknown.append(f"{item['name']}: missing capture")
            continue
        a, b, c, d = (crop(i, item["box"]) for i, _ in shots)
        level = item.get("level", 8)
        if differing(a, b, level) < item["min"]:
            unknown.append(f"{item['name']}: R4 does not move here")
        elif differing(c, d, level) < item["min"]:
            failures.append(f"{item['name']}: R5 frozen")
    return failures, unknown


def main(argv):
    negative = "--negative" in argv
    argv = [a for a in argv if a != "--negative"]
    expect = []
    if "--expect" in argv:
        at = argv.index("--expect")
        expect, argv = argv[at + 1].split(","), argv[:at] + argv[at + 2:]
    if len(argv) != 4:
        print(__doc__)
        return 2
    spec = json.loads(Path(argv[0]).read_text(encoding="utf-8"))[argv[1]]
    failures, unknown = check_scenario(spec, argv[2], argv[3])
    log = Path(argv[3]) / "game.log"
    if log.is_file():
        failures += check_log(log.read_text(encoding="utf-8", errors="replace"), **spec.get("log", {}), negative=negative)
    else:
        failures.append("missing R5 game.log")
    for line in failures:
        print("FAIL", line)
    for line in unknown:
        print("INCONCLUSIVE", line)
    verdict = 1 if failures else 2 if unknown else 0
    if expect and not any(line.startswith(tuple(expect)) for line in failures):
        verdict = 3
    print(("PASS", "FAIL", "INCONCLUSIVE", "NEGATIVE NOT PROVEN")[verdict])
    return verdict


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
