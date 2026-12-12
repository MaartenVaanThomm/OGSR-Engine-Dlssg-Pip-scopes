"""Offline gate for the paired R4 opaque capture. No device creation."""
import argparse
import csv
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
BUILD = Path("D:/Build/OGSR-vulkan-research/standalone")
ROOT = Path("D:/Gry/OGSR-GA-vulkan-research/gamedata/shaders").resolve()
FXC = Path("C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64/fxc.exe")
COMPILER = Path("C:/Windows/System32/d3dcompiler_47.dll")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def source(path, expected, base=ROOT):
    if Path(path).is_absolute():
        path = Path(path).relative_to(ROOT)
    path = (base / path).resolve()
    require(path.is_relative_to(base), "shader escaped dedicated install")
    require(sha(path.read_bytes().removeprefix(b"\xef\xbb\xbf")) == expected, f"source changed: {path}")
    return path


def parse(text, hit, codes, profiles=("vs_5_0", "ps_5_0"), base=ROOT):
    rows = iter([line.split("\t") for line in text.splitlines()])
    require(next(rows, None) == ["vkproof1", sha(COMPILER.read_bytes())], "compiler identity")
    stages = []
    for profile, code in zip(profiles, codes, strict=True):
        tag, name, entry, target, flags = next(rows)
        require((tag, entry, target, flags) == ("stage", "main", profile, "8"), "stage permutation")
        tag, path, digest = next(rows)
        require(tag == "source", "missing root")
        root = source(path, digest, base)
        # _CreateVS appends the skinning mode to the wrapper and cache key only.
        lens_skin = profile == "vs_5_0" and name == "3dss_reticle_0"
        stem = "3dss_reticle" if lens_skin else name
        require(root.name.lower() == (stem + "." + profile[:2]).lower(), "wrong wrapper source")
        macros, includes, compiled = [], [], []
        preprocessed = None
        for row in rows:
            if row[0] == "macro" and not includes and not preprocessed:
                _, key, value = row
                macros.append([key, value])
            elif row[0] in ("include", "compile"):
                kind, parent, requested, resolved, file_hash = row
                require((kind == "compile") == bool(preprocessed), "include phase")
                trace = compiled if preprocessed else includes
                require(0 <= int(parent) <= len(trace), "invalid include parent")
                candidate = base / "r3" / requested
                if not candidate.is_file():
                    candidate = base / requested
                require(source(resolved, file_hash, base) == candidate.resolve(), "include resolution")
                trace.append(row[1:])
            elif row[0] == "preprocessed" and not preprocessed:
                _, preprocessed = row
                require(len(bytes.fromhex(preprocessed)) == 32, "preprocessed hash")
            else:
                require(row == ["hit" if hit else "miss", code], "wrong cache path or DXBC")
                break
        else:
            raise ValueError("incomplete stage")
        require(macros and includes and preprocessed and compiled == ([] if hit else includes),
                "incomplete or inconsistent include trace")
        if lens_skin:
            require([pair for pair in macros if pair[0].startswith("SKIN_")] == [["SKIN_0", "1"]],
                    "wrong lens skinning permutation")
        stages.append(dict(name=name, entry=entry, profile=profile, flags=int(flags),
                           source=root.relative_to(base).as_posix(), sha256=digest, macros=macros,
                           includes=includes, preprocessed=preprocessed, dxbc=code))
    require(next(rows, None) is None, "extra stage")
    return stages


def match_stages(actual, expected):
    require(actual == expected, "shader provenance mismatch")


def recompile(stage, base=ROOT):
    with tempfile.TemporaryDirectory() as tmp:
        output = Path(tmp) / "shader.dxbc"
        command = [FXC, "/nologo", "/Zpr", "/E", stage["entry"], "/T", stage["profile"],
                   "/I", base / "r3", "/I", base, "/Fo", output]
        for key, value in stage["macros"]:
            command.extend(["/D", key + "=" + value])
        subprocess.run(command + [base / stage["source"]], check=True, stdout=subprocess.PIPE)
        require(sha(output.read_bytes()) == stage["dxbc"], "offline FXC bytecode mismatch")


def inspect(directory, hit):
    archive = directory / "draw.bin"
    log = directory / "game.log"
    proof = directory / "draw.bin.provenance"
    run = json.loads((directory / "run.json").read_text())
    require(run["mode"] == ("warm" if hit else "cold") and run["exit_code"] == 0, "wrong launch")
    issue = json.loads(subprocess.check_output([sys.executable, "-B", HERE.parent / "renderer_research" /
                                               "overlap/freeze.py", log, archive]))
    expected = json.loads((HERE / "opaque_control.json").read_text())["issue"]
    require(all(issue[k] == v for k, v in expected.items() if k not in ("archive_sha256", "frame")),
            "unexpected draw selection")
    hashes = subprocess.check_output([BUILD / "Release/vulkan_opaque_digest.exe", archive], text=True).splitlines()
    require(hashes[:2] == (HERE / "opaque.sha256").read_text().splitlines()[:2], "wrong shader pair")
    subprocess.run([BUILD / "Release/vulkan_reflect.exe", archive], check=True, stdout=subprocess.PIPE)
    stages = parse(proof.read_text(), hit, [line.split()[2] for line in hashes[:2]])
    csv_file, = directory.glob("*.bench.csv")
    with csv_file.open(newline="") as stream:
        row, = (r for r in csv.DictReader(stream) if int(r["engine_frame"]) == issue["frame"])
    require(row["play_frame"] == "314" and row["pip_ran"] == "1", "unexpected replay mapping")
    return run, stages, dict(issue=issue, hashes=hashes, log=sha(log.read_bytes()),
                             csv=sha(csv_file.read_bytes()), replay_frame=int(row["replay_frame"]), play_frame=314,
                             proof=sha(proof.read_bytes()), run=sha((directory / "run.json").read_bytes()))


def verify(cold, warm):
    a, left, first = inspect(cold, False)
    b, right, second = inspect(warm, True)
    match_stages(left, right)
    require(all(a[k] == b[k] for k in ("exe_sha256", "profile_sha256", "save_sha256", "replay_sha256",
                                       "arguments", "cache", "ordinal")), "different launch inputs")
    for stage in left:
        cache = Path(a["cache"]) / (stage["name"] + "." + stage["profile"][:2]) / ("main-" + stage["profile"] + "-8")
        require(sha(cache.read_bytes()[8:]) == stage["dxbc"], "stale cache payload")
        recompile(stage)
    return dict(compiler=sha(COMPILER.read_bytes()), fxc=sha(FXC.read_bytes()), exe=a["exe_sha256"],
                stages=left, cold=first, warm=second)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cold", type=Path)
    parser.add_argument("warm", type=Path)
    parser.add_argument("--candidate", action="store_true", help="print a new candidate for review")
    args = parser.parse_args()
    evidence = verify(args.cold, args.warm)
    if args.candidate:
        print(json.dumps(evidence, indent=2))
    else:
        pin = json.loads((HERE / "opaque_proof.json").read_text())
        match_stages(evidence["stages"], pin["stages"])
        require(evidence == pin, "evidence differs from pin")
        print("Verified cold compile, warm cache, reflected bindings and offline FXC bytes")
