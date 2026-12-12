"""Check one positive frozen range and each final-draw omission on both APIs.

Pass a ledger produced by freeze.py and the matching replay report prefix.
The launcher remains responsible for exit status, hardware and input identity.
"""
import argparse
import json
from pathlib import Path
import re


def check(text, api, ordinals, view, skip):
    """Require the draw and readback sequence, including the failing prefix."""
    if "D3D11 error:" in text or "D3D11 debug errors" in text or "debug queue failed:" in text:
        raise ValueError("debug layer failure")
    count = len(ordinals)
    if api == 12:
        marker = r"draw ordinal=(\d+) view=(\d+) GS bytes=\d+"
        depth = r"depth: changed pixels=(\d+) mismatched bytes=(\d+)"
        for expected in ("D3D12 GPU-based validation enabled (exclude from timing)",
                         f"iterations completed={int(not skip)}/1 final fence={count}",
                         "D3D12 final queue errors=no"):
            if text.splitlines().count(expected) != 1:
                raise ValueError(f"missing or duplicate {expected}")
    else:
        marker = r"draw ordinal (\d+), view (\d+), GS bytes \d+"
        depth = r"depth: changed pixels (\d+), original changed pixels \d+, mismatched bytes (\d+)"
    events = []
    coverage = []
    for line in text.splitlines():
        if line.startswith("draw ordinal"):
            draw = re.fullmatch(marker, line)
            if not draw or len(events) != len(coverage):
                raise ValueError("unexpected draw")
            events.append(tuple(map(int, draw.groups())))
        if line.startswith("depth:"):
            match = re.fullmatch(depth, line)
            if not match or len(events) != len(coverage)+1:
                raise ValueError("unexpected depth result")
            changed, mismatch = map(int, match.groups())
            omitted = skip and len(events) == count
            if (changed > 0) == omitted or (mismatch > 0) != omitted:
                raise ValueError("missing coverage or unexpected depth difference")
            coverage.append(changed)
    if events != [(ordinal, view) for ordinal in ordinals] or len(coverage) != count:
        raise ValueError("draw order, view or count mismatch")
    failures = re.findall(r"^replay failed: (.*)$", text, re.M)
    reason = "no output pixels changed" if api == 11 else ("velocity output mismatch" if view else "output mismatch")
    if failures != ([reason] if skip else []):
        raise ValueError(f"unexpected replay result {failures}")
    return coverage


def verify(prefix):
    draws = json.loads(Path(f"{prefix}.json").read_text())["draws"]
    view = draws[0]["view"]
    ordinals = [d["ordinal"] for d in draws]
    if not 1 <= len(draws) <= 8 or view not in (0, 1) or any(
            d["frame"] != draws[0]["frame"] or d["view"] != view or d["ordinal"] != ordinals[0]+i
            for i, d in enumerate(draws)):
        raise ValueError("invalid range")
    results = []
    for api in (11, 12):
        text = Path(f"{prefix}.det{api}.txt").read_text()
        coverage = check(text, api, ordinals, view, False)
        for k in range(1, len(draws)+1):
            fault = Path(f"{prefix}.skip{k}.{api}.txt").read_text()
            if check(fault, api, ordinals[:k], view, True) != coverage[:k-1]+[0]:
                raise ValueError("earlier coverage changed")
        results.append(coverage)
    if results[0] != results[1]:
        raise ValueError("API coverage mismatch")
    return dict(frame=draws[0]["frame"], view=view, ordinals=ordinals, depth_pixels=results[0])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("prefix", type=Path)
    print(json.dumps(verify(parser.parse_args().prefix)))
