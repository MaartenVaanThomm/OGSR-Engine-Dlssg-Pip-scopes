"""Generate the GA pilot. Use separate capture-free launches for timing."""

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import scope_cases
import scope_route

# Keep these source selections stable if the representative ranking changes.
CASES = {
    "walk": ("pso", "wpn_ak74", "calibration", {"traverse": True}),
    "shadow": ("pso", "wpn_ak74", "shadow", {"traverse": True}),
    "range": ("pso", "wpn_ak74", "village", {"zoom": True, "cycles": True}),
    "interior": ("acog", "wpn_m4_acog", "interior", {}),
    "window": ("acog", "wpn_m4_acog", "window", {}),
    "special": ("wpn_gauss", "wpn_gauss", "calibration", {}),
    "control": ("eotech", "wpn_m4_eotech", "village", {}),
}


def generate(data, output):
    scripts = {}
    for case, (suffix, host, scene, options) in CASES.items():
        scope = suffix if suffix == host else "wpn_addon_scope_" + suffix
        (pair,) = [p for p in data["pairs"] if (p["host"], p["scope"]) == (host, scope)]
        location = None
        if scene == "shadow":
            pose, *environment = scope_cases.SCENES["village"]
            location = ((*pose[:4], 0.63), *environment)
        if scene == "window":
            # Survey vertex 33154, offset from the NPC in the original window view.
            location = (
                (-220.5, -20.0281, -159.6, -0.18, 0),
                *scope_cases.SCENES["interior"][1:],
            )
        fixture = scope_cases.scenario(pair, scene, location=location)
        settle = 10500 if scene == "window" else 8000
        scripts[case] = scope_route.route(
            fixture.replace("settle 3500", f"settle {settle}"), **options
        )
    output.mkdir(parents=True, exist_ok=False)
    for case, script in scripts.items():
        (output / (case + ".imr")).write_text(script, encoding="ascii")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inventory", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    generate(json.loads(args.inventory.read_text(encoding="utf-8")), args.output)
