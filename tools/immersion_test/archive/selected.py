"""Run representative Phase 8 cases with only the selected videos. OpenAI GPT-6.3 Astra."""

import argparse
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import scope_matrix as matrix


def selection(plan):
    result = {}
    for name, case in plan["cases"].items():
        if not case["representative"]:
            continue
        scene, scope, host = name.split("__")
        video = (
            scene == "calibration"
            and (not case["control"] or scope == "wpn_addon_scope_eotech")
        ) or (scope, host) == ("wpn_addon_scope_pso", "wpn_ak74")
        result[name] = "video" if video else "timing"
    return result


def launch_timing(plan, script, dest, side):
    # A separate unlocked smoke test can outlive its own launcher. Wait outside
    # the lease, then let run_fixtures acquire the lock and check again.
    for attempt in range(3):
        try:
            return matrix.launch(plan, script, dest, side, False)
        except subprocess.CalledProcessError:
            if attempt == 2 or dest.exists():
                raise
            wait = subprocess.run(
                [
                    "pwsh",
                    "-NoProfile",
                    "-Command",
                    (
                        "$busy = Get-Process -Name 'xrEngine*','ffmpeg' -ErrorAction SilentlyContinue; "
                        "if (!$busy) { exit 1 }; "
                        "Write-Output 'Waiting outside the lock for existing processes'; "
                        "$busy | Wait-Process -Timeout 600 -ErrorAction Stop"
                    ),
                ],
                check=False,
            )
            if wait.returncode or dest.exists():
                raise


def timing(plan, folder, name, launch):
    script = folder / "timing.imr"
    expected = plan["cases"][name]["timing"]
    if launch:
        folder.mkdir(parents=True, exist_ok=True)
        if not script.exists():
            with script.open("x", encoding="ascii") as f:
                f.write(expected)
    if not folder.exists():
        return None
    if script.read_text(encoding="ascii") != expected:
        raise ValueError(f"Changed scenario {script}")
    complete = True
    for index, order in enumerate(plan["orders"], 1):
        for side in order:
            dest = folder / str(index) / side
            if launch:
                dest.parent.mkdir(exist_ok=True)
            elif not dest.exists() and not dest.with_suffix(".sha256.json").exists():
                complete = False
                continue

            def run(dest=dest, side=side):
                if not launch:
                    raise ValueError("Offline check cannot launch")
                launch_timing(plan, script, dest, side)

            matrix.step(dest, run)
    if not complete:
        if (folder / "timing.json").exists():
            raise ValueError(f"Missing timing evidence {folder}")
        return None
    audit = matrix.pilot_timing.audit(folder, scenario=script)
    if launch:
        matrix.write(folder / "timing.json", audit)
    return {"fps": audit["fps"], "gates": audit["gates"], "visual": "not sampled"}


def process(plan, root, name, kind, launch):
    if kind == "timing":
        return timing(plan, root / "timing-only" / name, name, launch)
    result = matrix.verify(root / name, plan["cases"][name])
    if result is None and launch:
        matrix.execute(plan, root, name)
        result = matrix.verify(root / name, plan["cases"][name])
        if result is None:
            raise ValueError(f"Incomplete case {name}")
    return result


def queue(root, data, selected):
    """Run one case at a time. Never hold the game lock in the coordinator."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import screen

    results = {}
    # Exercise the capture-free path first, then prioritize outstanding video.
    first = next(name for name, kind in selected.items() if kind == "timing")
    order = sorted(selected, key=lambda n: (n != first, selected[n] != "video"))
    checkpoint = root / "queue.json"
    prior = matrix.read(checkpoint) if checkpoint.exists() else None
    if prior and (
        prior["selection"] != selected
        or prior["manifest_sha256"] != matrix.sha(root / "manifest.json")
    ):
        raise ValueError("Queue and manifest differ")
    for name in order:
        if (root / "PAUSE").exists():
            print("Paused before", name, flush=True)
            return
        if (
            matrix.plan(
                Path(data["base"]), matrix.HERE.parents[1] / "bin_x64/xrEngine.exe"
            )
            != data
        ):
            raise ValueError("Changed inputs or harness")
        kind = selected[name]
        print("Starting", name, kind, flush=True)
        result = process(data, root, name, kind, True)
        if name in screen.PAIRS:
            dest = root / "scores" / name
            screen.compare(root, data, name, dest)
            result["visual"] = {
                key: matrix.read(dest / key / "screen.json")["stats"]
                for key in ("aa", "ab")
            }
        results[name] = result
        print("Measured", name, result["fps"], flush=True)
        regression = any(g["status"] == "regression" for g in result["gates"].values())
        if prior and name in prior["cases"]:
            if prior["cases"][name] != result or regression:
                raise ValueError(f"Review prior result in {name}")
            continue
        matrix.write(
            root / "queue.json",
            {
                "manifest_sha256": matrix.sha(root / "manifest.json"),
                "selection": selected,
                "cases": results,
                "remaining": [n for n in order if n not in results],
                "outside_sample": len(data["cases"]) - len(selected),
                "human": "pending",
            },
        )
        if regression:
            raise ValueError(f"Review timing regression in {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["list", "check", "run", "queue"])
    parser.add_argument("root", type=Path)
    parser.add_argument("names", nargs="*")
    args = parser.parse_args()
    root = args.root.resolve()
    data = matrix.read(root / "manifest.json")
    selected = selection(data)
    if len(selected) != 161 or list(selected.values()).count("video") != 21:
        raise ValueError("Unexpected GA sample")
    if args.command == "queue":
        if args.names:
            parser.error("Queue always covers the planned sample")
        return queue(root, data, selected)
    launch = args.command == "run"
    if (
        (launch and not 1 <= len(args.names) <= 8)
        or len(set(args.names)) != len(args.names)
        or not set(args.names) <= selected.keys()
    ):
        parser.error("Choose distinct selected names, one to eight per run")
    if args.command == "list":
        for name, kind in selected.items():
            print(kind, name)
        return
    if (
        launch
        and matrix.plan(
            Path(data["base"]), matrix.HERE.parents[1] / "bin_x64/xrEngine.exe"
        )
        != data
    ):
        raise ValueError("Changed inputs or harness")
    results = {}
    for name in args.names or selected:
        kind = selected[name]
        result = process(data, root, name, kind, launch)
        results[name] = result or "pending or partial"
        print(name, kind, result["fps"] if result else "pending or partial", flush=True)
    if not args.names:
        matrix.write(
            root / "selected.json",
            {
                "manifest_sha256": matrix.sha(root / "manifest.json"),
                "selection": selected,
                "outside_sample": len(data["cases"]) - len(selected),
                "cases": results,
            },
        )


if __name__ == "__main__":
    main()
