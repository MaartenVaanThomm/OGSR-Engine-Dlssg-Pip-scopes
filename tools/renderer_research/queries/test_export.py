"""Run the WARP export and verify its independent schema and tick accounting."""
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile

executable = Path(sys.argv[1])
reconciler = Path(__file__).resolve().parent.parent / "timing" / "reconcile.py"
spec = importlib.util.spec_from_file_location("reconcile", reconciler)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)

with tempfile.TemporaryDirectory(prefix="queries-warp-") as directory:
    output = Path(directory) / "sample.json"
    subprocess.run([str(executable), "--output", str(output)], check=True)
    data = json.loads(output.read_text(encoding="utf-8"))
    expected_key = {"frame": 1000, "view": "pip", "invocation": 42}
    assert data["expected_views"][0]["key"] == expected_key
    assert data["observed_views"][0]["key"] == expected_key
    result = module.reconcile(data)
    root = result["views"][0]["root"]
    children = root["children"]
    assert [child["id"] for child in children] == ["Gbuffer", "gap", "lights", "combine"]
    assert children[1]["start"] == children[0]["end"]
    assert children[1]["end"] == children[2]["start"]
    assert children[1]["duration_ticks"] > 0
    assert root["covered_ticks"] == sum(child["duration_ticks"] for child in children)
    assert root["unresolved_ticks"] == root["duration_ticks"] - root["covered_ticks"]
