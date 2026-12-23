"""GA stationary matrix. Only the explicit run command can launch the game."""

import argparse
import csv
import hashlib
import html
import io
import json
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import pilot_coverage
import pilot_timing
import scope_cases
import scope_inventory
import scope_route

GIB = 1024**3
RADII = {
    ("wpn_addon_scope_pso", "wpn_ak74"): 57,
    ("wpn_gauss", "wpn_gauss"): 70,
    ("wpn_addon_scope_acog", "wpn_m4_acog"): 75,
}
MODES = {"A": "Off", "B": "On"}


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def read(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def write(path, data):
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(data, indent=2, allow_nan=False), encoding="utf-8")
    tmp.replace(path)


def cases(data):
    reps = scope_cases.representatives(data)
    pairs = sorted(data["pairs"], key=lambda p: (p not in reps, p["scope"], p["host"]))
    result = {}
    for scene in scope_cases.SCENES:
        for p in pairs if scene == "calibration" else reps:
            scope, host = p["scope"], p["host"]
            name = f"{scene}__{scope}__{host}".lower()
            if name in result:
                raise ValueError(f"Duplicate case {name}")
            timing = scope_cases.scenario(p, scene)
            video = scope_route.route(timing.replace("settle 3500", "settle 8000"))
            result[name] = {
                "timing": timing,
                "video": video,
                "representative": p in reps,
                "radius": RADII.get((scope, host)),
                "control": timing.splitlines()[0].endswith(" control"),
            }
    return result


def plan(base, exe):
    raw = base / "inventory-01/A/resolved.inventory"
    try:
        text = raw.read_text(encoding="utf-8-sig")
    except UnicodeDecodeError:
        text = raw.read_text(encoding="cp1251")
    data = scope_inventory.manifest(csv.DictReader(io.StringIO(text)))
    apps = {s: base / s / "_appdata_" for s in MODES}
    saves = {sha(app / "savedgames/test.sav") for app in apps.values()}
    if len(saves) != 1:
        raise ValueError("Save mismatch")
    tools = [p for p in HERE.iterdir() if p.suffix in (".ps1", ".py")]
    return {
        "base": str(base),
        "exe": str(exe),
        "exe_sha256": sha(exe),
        "save_sha256": saves.pop(),
        "profiles": {s: sha(a / "user_ogsr.ltx") for s, a in apps.items()},
        "inventory": sha(raw),
        "harness": {p.name: sha(p) for p in sorted(tools)},
        "unpaired": sorted(
            set(data["detachable"]) - {p["scope"] for p in data["pairs"]}
        ),
        "orders": list(pilot_timing.ORDERS),
        "cases": cases(data),
    }


def hashes(folder):
    return {
        p.relative_to(folder).as_posix(): sha(p)
        for p in folder.rglob("*")
        if p.is_file()
    }


def step(folder, action):
    seal = folder.with_name(folder.name + ".sha256.json")
    if seal.exists():
        if not folder.is_dir() or read(seal) != hashes(folder):
            raise ValueError(f"Evidence changed: {folder}")
        return
    if folder.exists():
        raise ValueError(f"Unsealed output, archive before retry: {folder}")
    if shutil.disk_usage(folder.parent).free < 22 * GIB:
        raise OSError("Less than 20 GiB reserve plus 2 GiB working space")
    action()
    files = hashes(folder)
    if not files:
        raise ValueError("No evidence")
    write(seal, files)


def launch(plan, script, dest, side, video):
    cmd = [
        "pwsh",
        "-NoProfile",
        "-File",
        HERE / "run_fixtures.ps1",
        "-Install",
        Path(plan["base"]) / side,
        "-Exe",
        plan["exe"],
        "-Scenario",
        script,
        "-OutDir",
        dest,
        "-Mode",
        MODES[side],
    ]
    if video:
        cmd += ["-CaptureRoute", "-CaptureFps", "120"]
    subprocess.run(cmd, check=True)
    folder = dest / script.stem
    meta = read(folder / "meta.json")
    if (
        any(meta[k].lower() != plan[k] for k in ("exe_sha256", "save_sha256"))
        or meta["profile_sha256"].lower() != plan["profiles"][side]
        or meta["optimization_mode"] != MODES[side]
        or meta["exit_reason"] != "done"
        or meta["timing_only"] != (not video)
        or meta["install_warnings"]
        or sha(folder / "resolved.inventory") != plan["inventory"]
        or sha(folder / "scenario.imr") != sha(script)
    ):
        raise ValueError(f"Unexpected run identity: {folder}")
    if video:
        import scope_video

        scope_video.telemetry(folder)
        if not (folder / "video.mp4").stat().st_size:
            raise ValueError("Empty video")


def execute(plan, root, name):
    case = plan["cases"][name]
    folder = root / name
    folder.mkdir(exist_ok=True)

    def run(key, side, dest):
        script = folder / (key + ".imr")
        if not script.exists():
            script.write_text(case[key], encoding="ascii")
        if script.read_text(encoding="ascii") != case[key]:
            raise ValueError("Changed scenario")
        dest.parent.mkdir(parents=True, exist_ok=True)
        step(dest, lambda: launch(plan, script, dest, side, key == "video"))

    for label, side in (("ref", "A"), ("repeat", "A"), ("candidate", "B")):
        run("video", side, folder / label)
    timing = folder / "timing"
    for index, order in enumerate(plan["orders"], 1):
        for side in order:
            run("timing", side, timing / str(index) / side)
    audit = pilot_timing.audit(timing, scenario=folder / "timing.imr")
    write(folder / "timing.json", audit)
    visual = {}
    if case["control"] or case["radius"]:
        import scope_video

        for key, label in (("aa", "repeat"), ("ab", "candidate")):
            out = folder / key
            step(
                out,
                lambda label=label, out=out: scope_video.analyze(
                    folder / "ref/video", folder / label / "video", out, case["radius"]
                ),
            )
            visual[key] = pilot_coverage.summarize(read(out / "report.json"))
    result = {
        "fps": audit["fps"],
        "gates": audit["gates"],
        "visual": visual or "mask_required",
        "human": "pending",
    }
    write(folder / "result.json", result)
    write(
        folder / "summary.sha256.json",
        {k: sha(folder / k) for k in ("timing.json", "result.json")},
    )
    print(
        name, result["fps"], [v["status"] for v in audit["gates"].values()], flush=True
    )


def expected_steps(case):
    names = ["ref", "repeat", "candidate"]
    names.extend(f"timing/{i}/{side}" for i in range(1, 7) for side in "AB")
    if case["control"] or case["radius"]:
        names.extend(["aa", "ab"])
    return names


def verify(folder, case):
    complete = True
    for name in expected_steps(case):
        dest = folder / name
        seal = dest.with_name(dest.name + ".sha256.json")
        if not seal.exists():
            if dest.exists():
                raise ValueError(f"Unsealed output: {dest}")
            complete = False
        elif not dest.is_dir() or not read(seal) or hashes(dest) != read(seal):
            raise ValueError(f"Evidence changed: {dest}")
    if not (folder / "result.json").exists():
        return None
    if not complete:
        raise ValueError(f"Missing evidence: {folder}")
    for key in ["video", "timing"]:
        if (folder / (key + ".imr")).read_text(encoding="ascii") != case[key]:
            raise ValueError(f"Unexpected script in {folder}")
    if read(folder / "summary.sha256.json") != {
        k: sha(folder / k) for k in ("timing.json", "result.json")
    }:
        raise ValueError(f"Changed summary: {folder}")
    return read(folder / "result.json")


def report(root, data):
    results = {}
    rows = []
    for name, case in data["cases"].items():
        folder = root / name
        if not folder.exists():
            results[name] = "pending"
            continue
        result = verify(folder, case)
        if not result:
            results[name] = "partial"
            rows.append(f"<tr><td>{name}</td><td>Partial</td></tr>")
            continue
        results[name] = result
        timings = read(folder / "timing.json")
        bars = []
        for pair in timings["samples"]:
            for side, color in [("A", "#366b90"), ("B", "#138463")]:
                ms = pair[side]["mean_ms"]
                bars.append(
                    f'<i title="{side} {ms:.3f} ms" style="background:{color};height:{ms * 3:.1f}px"></i>'
                )
        gates = " · ".join(f"{key} {v['status']}" for key, v in result["gates"].items())
        visual = result["visual"]
        links = []
        if isinstance(visual, dict):
            for key, stats in visual.items():
                skipped = sum(stats["excluded"].values())
                links.append(
                    f'<a href="{name}/{key}/report.json">{key.upper()} {stats["status"]} ({skipped} excluded)</a>'
                )
                for clip in sorted((folder / key).rglob("*.avi")):
                    links.append(
                        f'<a href="{html.escape(clip.relative_to(root).as_posix())}">{html.escape(clip.name)}</a>'
                    )
        else:
            links.append("Mask required")
        fps = result["fps"]
        rows.append(
            f'<tr><td><a href="{name}/result.json">{name}</a></td><td>{fps["A"]:.2f} / {fps["B"]:.2f}</td>'
            f'<td>{"".join(bars)}</td><td><a href="{name}/timing.json">{gates}</a></td><td>{" · ".join(links)}</td></tr>'
        )
    pending = [k for k, v in results.items() if v == "pending"]
    write(root / "coverage.json", {"unpaired": data["unpaired"], "cases": results})
    page = f"""<!doctype html><meta charset="utf-8"><title>GA scope matrix</title>
    <style>body{{font:16px system-ui;margin:2rem;color:#203040}}td,th{{padding:10px;border-bottom:1px solid #ddd;text-align:left}}i{{display:inline-block;width:6px;margin:1px}}a{{color:#16578c}}</style>
    <h1>GA stationary scope matrix</h1><p>OpenAI GPT-6.3 Astra · Human acceptance pending</p>
    <p>{len(pending)} pending of {len(results)} · Unpaired {html.escape(str(data["unpaired"]))} · <a href="coverage.json">Coverage JSON</a></p>
    <p>Each pair shows Off (blue) then On (green). Hover for milliseconds. Screening cannot establish equivalence.</p>
    <table><tr><th>Case</th><th>FPS Off / On</th><th>Mean ms</th><th>Timing gates</th><th>Visual evidence</th></tr>
    {"".join(rows)}</table><details><summary>Pending cases</summary>{"<br>".join(pending)}</details>"""
    (root / "index.html").write_text(page, encoding="utf-8")
    print(len(pending), "pending")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["plan", "run", "check"])
    parser.add_argument("base", type=Path)
    parser.add_argument("root", type=Path)
    parser.add_argument("names", nargs="*")
    args = parser.parse_args()
    root = args.root.resolve()
    manifest = root / "manifest.json"
    data = plan(args.base.resolve(), HERE.parents[1] / "bin_x64/xrEngine.exe")
    if args.command == "plan":
        root.mkdir(parents=True, exist_ok=False)
        write(manifest, data)
    elif read(manifest) != data:
        raise ValueError("Inputs or harness changed. Start a fresh matrix.")
    print(
        len(data["cases"]),
        "cases, unpaired",
        data["unpaired"],
        shutil.disk_usage(root).free // GIB,
        "GiB free",
    )
    if args.command == "run":
        if (
            not 1 <= len(args.names) <= 8
            or len(set(args.names)) != len(args.names)
            or not set(args.names) <= data["cases"].keys()
        ):
            parser.error("Select 1 to 8 distinct manifest names")
        for name in args.names:
            if verify(root / name, data["cases"][name]) is None:
                execute(data, root, name)
    report(root, data)


if __name__ == "__main__":
    main()
