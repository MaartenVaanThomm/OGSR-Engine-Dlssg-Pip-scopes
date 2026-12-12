"""Run the WARP export and verify its independent schema and tick accounting."""
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile

reconciler = Path(__file__).resolve().parent.parent / "timing" / "reconcile.py"
spec = importlib.util.spec_from_file_location("reconcile", reconciler)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def main():
    executable = Path(sys.argv[1])
    with tempfile.TemporaryDirectory(prefix="queries-warp-") as directory:
        output = Path(directory) / "sample.json"
        subprocess.run([str(executable), "--output", str(output)], check=True)
        data = json.loads(output.read_text(encoding="utf-8"), object_pairs_hook=module._unique_object)
        expected_keys = [{"frame": 1000, "view": "pip", "invocation": 42},
                         {"frame": 1000, "view": "main", "invocation": 91}]
        for field in ("expected_views", "observed_views"):
            check([view["key"] for view in data[field]] == expected_keys, f"unexpected {field} keys")
        result = module.reconcile(data)
        for view in result["views"]:
            root = view["root"]
            children = root["children"]
            check([child["id"] for child in children] == ["Gbuffer", "gap", "lights", "combine"],
                  "unexpected child spans")
            check(children[1]["start"] == children[0]["end"], "gap does not start at Gbuffer end")
            check(children[1]["end"] == children[2]["start"], "gap does not end at lights start")
            check(children[1]["duration_ticks"] > 0, "gap must have positive duration")
            check(root["covered_ticks"] == sum(child["duration_ticks"] for child in children),
                  "incorrect covered ticks")
            check(root["unresolved_ticks"] == root["duration_ticks"] - root["covered_ticks"],
                  "incorrect unresolved ticks")


if __name__ == "__main__":
    main()
