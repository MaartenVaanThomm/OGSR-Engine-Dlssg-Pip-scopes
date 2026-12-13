"""Offline survey and verification for two-frame moving R4 captures (Phase 3.3).

Author: Claude Sonnet 5.5

  moving.py survey game.log          group main-view static ordinals by capture-local VS/PS id
  moving.py verify DIR [options]     fail-closed check of a run_capture.ps1 -Moving output

No device is created. Reuses the DX12 motion validator (tools/renderer_research/overlap).
"""
import argparse
import hashlib
import json
import re
import subprocess
import sys
from collections import OrderedDict
from pathlib import Path

HERE = Path(__file__).resolve().parent
OVERLAP = HERE.parent / "renderer_research" / "overlap"
sys.path.insert(0, str(OVERLAP))
import freeze  # noqa: E402
import motion  # noqa: E402
import selection  # noqa: E402

DIGEST = Path("D:/Build/OGSR-vulkan-research/standalone/Release/vulkan_opaque_digest.exe")
IMR_SHA256 = "b43077c31d8aa8b9d0991b35103497221dd7aebf33fff6ccb88d75882f7015ff"
PROFILE_SHA256 = "cdb53f3c46c0d79cbfdb695f99c92955ab1ad6dfe0f594dd05d231e63682c2d5"
SAVE_SHA256 = "7bd26e8808cd0a81d2ce005f40715968fc89279173359ca079ceed5b1e471799"
OFFSETS = (64, 192)
SUFFIXES = ("0.pip", "0.main", "1.pip", "1.main")
HEX64 = re.compile(r"[0-9a-f]{64}")
RUN_KEYS = ("moving", "ordinal", "offset", "arguments", "exit_code", "imr_sha256", "profile_sha256",
            "save_sha256", "exe_sha256", "lens_trace", "expect_vs", "expect_ps")


def require(ok, message):
    if not ok:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def expected_arguments(offset, lens_trace=False):
    """Exact command line run_capture.ps1 -Moving builds; keep in sync with it."""
    return ("-nodlssg -r4_stationary -r4_snapshot -r4_freeze -r4_freeze_motion"
            + (" -r4_lens_trace" if lens_trace else "")
            + f" -r4_draw_capture -r4_draw_offset {offset}"
            + r" -immersion_replay immersion_replay\r5_motion.imr"
            + " -start server(test/single/alife/load) client(localhost)")


def frame_groups(lines):
    """Split a motion log into its two frame groups, as motion.analyze does."""
    lines = list(lines)
    freezes = [i for i, line in enumerate(lines) if freeze.MARKER.search(line)]
    require(len(freezes) == 4, "expected four R4FREEZE records")
    return [lines[:freezes[2]], lines[freezes[2]:]]


def survey(lines):
    """Main-view groups per frame, plus joint candidates usable by the engine's single ordinal.

    The engine applies one OGSR_FREEZE_ORDINAL to PiP and main in both frames, and motion.analyze
    requires identical geometry arguments in all four captures. A joint candidate is an ordinal
    that is a non-fallback slot in all four lists with equal pass/base/start/count and equal
    VS/PS/GS ids between PiP and main of the same frame."""
    frames, lists = [], []
    for group in frame_groups(lines):
        model = selection.reconstruct(group, "legacy")
        rows = {view: next(r for r in model["original"] if r["scope"] == ["opaque", view, "static"])["slots"]
                for view in ("pip", "main")}
        lists.append(rows)
        groups = OrderedDict()
        for ordinal, slot in enumerate(rows["main"]):
            if "snapshot" in slot:
                snap = slot["snapshot"]
                groups.setdefault((snap["vs"], snap["ps"], snap["gs"]), []).append(ordinal)
        frames.append({"frame": model["frame"], "slots": len(rows["main"]),
                       "pip_slots": len(rows["pip"]),
                       "fallbacks": sum("fallback" in s for s in rows["main"]),
                       "groups": [{"vs": k[0], "ps": k[1], "gs": k[2], "count": len(v), "first": v[:8]}
                                  for k, v in groups.items()]})
    joint = OrderedDict()
    for ordinal in range(min(len(r) for rows in lists for r in rows.values())):
        slots = [rows[view][ordinal] for rows in lists for view in ("pip", "main")]
        if any("snapshot" not in s for s in slots):
            continue
        snaps = [s["snapshot"] for s in slots]
        geometry = {tuple(x[k] for k in ("passindex", "basev", "starti", "count")) for x in snaps}
        ids = [tuple(snaps[i][k] for k in ("vs", "ps", "gs")) for i in range(4)]
        if len(geometry) == 1 and ids[0] == ids[1] and ids[2] == ids[3]:
            joint.setdefault((ids[0], ids[2]), []).append(ordinal)
    return {"frames": frames,
            "joint": [{"frame0_ids": list(k[0]), "frame1_ids": list(k[1]), "ids_stable": k[0] == k[1],
                       "count": len(v), "first": v[:8]} for k, v in joint.items()]}


def provenance_stages(text):
    """Stage identity rows from one vkproof1 sidecar (cache hit/miss kept separately)."""
    rows = [line.split("\t") for line in text.splitlines()]
    require(rows and len(rows[0]) == 2 and rows[0][0] == "vkproof1" and HEX64.fullmatch(rows[0][1]),
            "provenance header")
    stages, current = [], None
    for row in rows[1:]:
        if row[0] == "stage":
            require(len(row) == 5 and current is None, "provenance stage row")
            current = {"name": row[1], "entry": row[2], "profile": row[3], "flags": row[4]}
        elif row[0] == "source" and current is not None and "source" not in current:
            require(len(row) == 3 and HEX64.fullmatch(row[2]), "provenance source row")
            current["source"] = row[2]
        elif row[0] in ("hit", "miss") and current is not None:
            require(len(row) == 2 and HEX64.fullmatch(row[1]) and "source" in current, "provenance result row")
            current["dxbc"], current["cache"] = row[1], row[0]
            stages.append(current)
            current = None
    require(current is None and len(stages) in (2, 3), "incomplete provenance")
    kinds = [s["profile"][:2] for s in stages]
    require(kinds == (["vs", "ps"] if len(stages) == 2 else ["vs", "gs", "ps"]), "unexpected stage order")
    return stages


def digest_pair(archive, exe):
    """VS/PS hashes printed by the digest tool. It exits nonzero on the PiP archive (no velocity
    attachment) after printing both lines, so require the lines, not the exit code."""
    out = subprocess.run([str(exe), str(archive)], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                         text=True).stdout
    rows = [line.split() for line in out.splitlines()[:2]]
    require(len(rows) == 2 and rows[0][0] == "vs" and rows[1][0] == "ps"
            and all(len(r) == 3 and HEX64.fullmatch(r[2]) for r in rows), "digest output")
    return rows[0][2], rows[1][2]


def verify(directory, expect_vs=None, expect_ps=None, digest=DIGEST, require_digest=True):
    d = Path(directory)
    require(d.is_dir(), "missing output directory")
    for value in (expect_vs, expect_ps):
        require(value is None or HEX64.fullmatch(value), "malformed expected shader hash")
    require((expect_vs is None) == (expect_ps is None), "give both or neither of expect-vs and expect-ps")
    run = json.loads((d / "run.json").read_text(encoding="utf-8"))
    require(run.get("moving") is True and run.get("exit_code") == 0, "not a successful moving run")
    require(all(k in run for k in RUN_KEYS), "run.json lacks moving fields")
    ordinal, offset = run["ordinal"], run["offset"]
    require(isinstance(ordinal, int) and not isinstance(ordinal, bool) and ordinal >= 0, "bad ordinal")
    require(offset in OFFSETS, "unsupported offset")
    require(isinstance(run["lens_trace"], bool), "bad lens_trace")
    require(run["arguments"] == expected_arguments(offset, run["lens_trace"]), "unexpected arguments")
    require(tuple(run[k].lower() for k in ("imr_sha256", "profile_sha256", "save_sha256")) ==
            (IMR_SHA256, PROFILE_SHA256, SAVE_SHA256), "unexpected replay inputs")
    require((run["expect_vs"] or None) == expect_vs and (run["expect_ps"] or None) == expect_ps,
            "expected hashes differ from launch")
    names = {"run.json", "game.log"}
    for suffix in SUFFIXES:
        names |= {f"draw.bin.{suffix}", f"draw.bin.{suffix}.provenance"}
    present = {p.name for p in d.iterdir()} - {"moving.json"}
    csvs = {n for n in present if n.endswith(".bench.csv")}
    require(len(csvs) == 1 and next(iter(csvs)).startswith("r5_motion_"), "expected one r5_motion bench CSV")
    require(present == names | csvs, "unexpected output file set")
    archives = [(d / f"draw.bin.{s}").read_bytes() for s in SUFFIXES]
    with (d / "game.log").open(encoding="utf-8") as stream:
        report = motion.analyze(stream, archives)
    require(report["ordinal"] == ordinal, "captured ordinal differs from requested")
    flat = [item for frame in report["draws"] for item in frame]
    require([i["archive_sha256"] for i in flat] == [sha(a) for a in archives], "archive hash mismatch")
    # D3D11 shader identity: all four provenance files agree across views and frames.
    stages = [provenance_stages((d / f"draw.bin.{s}.provenance").read_text(encoding="utf-8"))
              for s in SUFFIXES]
    identity = [[{k: v for k, v in s.items() if k != "cache"} for s in st] for st in stages]
    require(all(i == identity[0] for i in identity), "shader provenance differs across the four captures")
    vs = next(s["dxbc"] for s in stages[0] if s["profile"].startswith("vs"))
    ps = next(s["dxbc"] for s in stages[0] if s["profile"].startswith("ps"))
    if expect_vs:
        require((vs, ps) == (expect_vs, expect_ps), "captured shader pair is not the requested pair")
    if digest and Path(digest).is_file():
        pairs = [digest_pair(d / f"draw.bin.{s}", digest) for s in SUFFIXES]
        require(all(p == (vs, ps) for p in pairs), "archive shader bytes differ from provenance")
    else:
        require(not require_digest, "digest tool missing")
    if require_digest:
        from verify_proof import parse, recompile, match_stages, COMPILER, FXC
        pin = json.loads(Path(__file__).with_name("opaque_proof.json").read_text())
        require(sha(COMPILER.read_bytes()) == pin["compiler"] and sha(FXC.read_bytes()) == pin["fxc"], "compiler drift")
        require(run.get("mode") in ("cold", "warm"), "unknown cache mode")
        proofs = []
        for suffix in SUFFIXES:
            data = (d / f"draw.bin.{suffix}.provenance").read_bytes()
            parsed = parse(data.decode(), run["mode"] == "warm", [vs, ps])
            match_stages(parsed, pin["stages"])
            proofs.append(sha(data))
        for stage in parsed:
            recompile(stage)
        report["verified"] = dict(compiler=pin["compiler"], fxc=pin["fxc"],
                                  sidecars=proofs, stages_sha256=sha(json.dumps(parsed, sort_keys=True).encode()))
    report.update(provenance={"vs": vs, "ps": ps,
                              "gs": [s["dxbc"] for s in stages[0] if s["profile"].startswith("gs")],
                              "cache": [[s["cache"] for s in st] for st in stages]},
                  archives={f"draw.bin.{s}": sha(a) for s, a in zip(SUFFIXES, archives)},
                  inputs={k: run[k] for k in ("exe_sha256", "imr_sha256", "profile_sha256", "save_sha256")},
                  offset=offset)
    return report


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    s = sub.add_parser("survey")
    s.add_argument("log", type=Path)
    v = sub.add_parser("verify")
    v.add_argument("directory", type=Path)
    v.add_argument("--expect-vs")
    v.add_argument("--expect-ps")
    v.add_argument("--digest", type=Path, default=DIGEST)
    v.add_argument("--no-digest", action="store_true", help="skip the archive digest cross-check")
    args = parser.parse_args(argv)
    try:
        if args.command == "survey":
            with args.log.open(encoding="utf-8") as stream:
                result = survey(stream)
            for frame in result["frames"]:
                print(f"frame {frame['frame']}: main {frame['slots']} slots ({frame['fallbacks']} fallbacks), "
                      f"pip {frame['pip_slots']} slots")
                for g in frame["groups"]:
                    print(f"  main vs {g['vs']} ps {g['ps']} gs {g['gs']}: {g['count']} draws, first {g['first']}")
            print("joint candidates (usable with -Ordinal):")
            for g in result["joint"]:
                print(f"  ids {g['frame0_ids']} -> {g['frame1_ids']} stable={g['ids_stable']}: "
                      f"{g['count']} ordinals, first {g['first']}")
            return 0
        else:
            result = verify(args.directory, args.expect_vs and args.expect_vs.lower(),
                            args.expect_ps and args.expect_ps.lower(),
                            None if args.no_digest else args.digest, not args.no_digest)
        print(json.dumps(result, indent=2))
    except (OSError, UnicodeError, ValueError, KeyError, StopIteration) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
