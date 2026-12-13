"""Check the yard swapchain captures. Requires NumPy."""
import hashlib
import json
import sys
from pathlib import Path
import numpy as np


def analyze(folder):
    def read(name):
        return np.fromfile(folder / (name + ".bgra"), np.uint8).reshape(720, 1280, 4)
    main, pip, repeat, moved = map(read, ("main", "pip", "repeat", "moved"))
    if not np.array_equal(pip, repeat):
        raise ValueError("unstable repeated frame")
    diff = np.any(main != pip, axis=2)
    if not diff.any() or not all((a[:, :, 3] == 255).all() for a in (main, pip, moved)):
        raise ValueError("no inset or invalid alpha")
    y, x = np.where(diff)
    bounds = [int(x.min()), int(y.min()), int(x.max()), int(y.max())]
    if bounds != [640, 10, 1269, 366]:
        raise ValueError(bounds)
    # Map each inset pixel center to the nearest full-frame pixel center.
    inner = pip[13:364, 643:1267, :3].astype(float)
    yy = ((np.arange(351) + .5) * 720 / 351).astype(int)
    xx = ((np.arange(624) + .5) * 1280 / 624).astype(int)
    def distance(image):
        return float(np.abs(inner - image[yy[:, None], xx, :3]).mean())
    if not distance(moved) < distance(main) or len(np.unique(inner.reshape(-1, 3), axis=0)) < 32:
        raise ValueError("inset fails camera discrimination")
    return dict(changed=int(diff.sum()), bounds=bounds, repeat_exact=True,
                mean_absolute_rgb_120=distance(moved), mean_absolute_rgb_0=distance(main))


def cross_api(folder, reference):
    vk = np.fromfile(folder / "moved.bgra", np.uint8).reshape(720, 1280, 4)[:, :, [2, 1, 0, 3]]
    result = {}
    for arm, switch in (("0a", "-r4"), ("0r", "-r5")):
        root = reference / arm
        run = json.loads((root / "run.json").read_text(encoding="utf-8-sig"))
        if (run["revision"] != "f8b023f253c29b8bfd043e511f53de60b556c14f" or run["exit"]
                or run["args"] != "-nodlssg -r5_yard_test " + switch
                or hashlib.sha256((root / "game.log").read_bytes()).hexdigest() != run["log_sha256"]):
            raise ValueError("unexpected reference")
        raw = (root / "image.120.rgba").read_bytes()
        diff = np.abs(vk.astype(int) - np.frombuffer(raw, np.uint8).reshape(vk.shape))
        result[switch] = dict(reference=hashlib.sha256(raw).hexdigest(),
                              pixels=int(diff.any(axis=2).sum()), channels=int((diff != 0).sum()),
                              max=int(diff.max()), mean=float(diff.mean()))
    return result


if __name__ == "__main__":
    folder = Path(sys.argv[1])
    report = analyze(folder)
    if len(sys.argv) > 2:
        report["cross_api"] = cross_api(folder, Path(sys.argv[2]))
    print(json.dumps(report, indent=2))
