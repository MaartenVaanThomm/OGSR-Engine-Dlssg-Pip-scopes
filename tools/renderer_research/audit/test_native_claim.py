#!/usr/bin/env python3
"""Native-claim tests for r5audit_check.py (2G audit extension).

Author - GLM 5.3 Flash (worker Z, T3 Code) - 22 December 2026.

The positive fixture is transformed from the REAL hybrid run D:/m2r/h5
(exe b9feb7a7d2e06e52): its R5AUDIT v=2 block, hooks, total, queues and stacks
are the engine's own output. The transform removes every D3D11 event and every
11On12 submission so the block describes what a native run must look like;
totals are recomputed by the same arithmetic as the checker. The CDB fixture
is generated to reconcile that block independently. The hybrid-as-native
negative uses the h5 log untouched. Skips if D:/m2r/h5 is missing.

Run: py -3 -B -m unittest discover -s tools/renderer_research/audit -p "test_*.py"
"""

import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

CHECK = os.path.join(os.path.dirname(os.path.abspath(__file__)),
                     "r5audit_check.py")
FIXTURE_DIR = r"D:/m2r/h5"

PREFIX = r"(?:\[[^\]\r\n]*\]\s*)*"
BEGIN_RE = re.compile(PREFIX + r"(R5AUDIT begin v=2 mode=)hybrid( exe=)([0-9a-z]+)\s*$", re.MULTILINE)
BEGIN_NATIVE_RE = re.compile(PREFIX + r"(R5AUDIT begin v=2 mode=)native( exe=)([0-9a-z]+)\s*$", re.MULTILINE)
ROW_RE = re.compile(PREFIX + r"R5AUDIT row (\w+) (\d+)\s*$", re.MULTILINE)
EV_RE = re.compile(
    PREFIX + r"R5AUDIT ev (d3d12|d3d11dev|d3d11ctx) (\S+) "
    r"(startup|loading|menu|game|pause|resize|shutdown) (\S+) (\S+) (\S+) "
    r"(\S+) (\d+) ([0-9a-f]{8}|-)\s*$", re.MULTILINE)
TOTAL_RE = re.compile(PREFIX + r"R5AUDIT total (.*)\s*$", re.MULTILINE)
STACK_RE = re.compile(PREFIX + r"R5AUDIT stack ([0-9a-f]{8})(?: .*)?\s*$")


def _transform_native(text):
    """Turn the real hybrid block into the shape a native run must show."""
    out = []
    removed_on12 = 0
    for line in text.splitlines():
        if BEGIN_RE.search(line):
            line = BEGIN_RE.sub(
                lambda m: m.group(1) + "native" + m.group(2) + m.group(3),
                line)
            out.append(line)
            continue
        m = ROW_RE.match(line)
        if m and m.group(1) == "on12":
            out.append(line.replace("row on12 1", "row on12 0"))
            continue
        if "R5AUDIT queue q1 other on12" in line:
            continue
        m = EV_RE.match(line)
        if m:
            fam, slot = m.group(1), m.group(2)
            origin = m.group(7)
            if fam != "d3d12":
                removed_on12 += 0
                continue  # native must show no D3D11 work at all
            if origin == "on12/on12":
                removed_on12 += 1
                continue
        if "d11on12=1" in line:
            line = line.replace("mode=hybrid", "mode=native") \
                       .replace("partial=1", "partial=0") \
                       .replace("d11on12=1", "d11on12=0")
        out.append(line)
    events = sum(1 for l in out if EV_RE.match(l))
    out = [re.sub(r"(R5AUDIT end rows=12 events=)\d+",
                  lambda m, e=events: m.group(1) + str(e), l)
           for l in out if "R5AUDIT executed" not in l]
    text = "\n".join(out) + "\n"

    # Recompute the total line from the surviving events, with the same
    # bucket rules as the checker (small, on purpose).
    sums = {k: 0 for k in (
        "ecl", "ecl_engine", "ecl_on12", "ecl_untagged", "ecl_foreign",
        "ecl_tool", "d3d11_imm", "d3d11_def", "d3d11_other", "d3d11_dev",
        "d3d11_exec", "d3d11_finish", "ecl_replay", "ecl_present",
        "ecl_driver", "d3d11_diag", "d3d11_tool", "d3d11_driver",
        "d3d11_present", "d3d11_swapchain")}
    for line in out:
        m = EV_RE.match(line)
        if not m:
            continue
        fam, origin, count = m.group(1), m.group(7), int(m.group(8))
        if fam != "d3d12":
            continue
        who, _, lists = origin.partition("/")
        if who.startswith("engine:") and lists == "ours":
            sums["ecl_engine"] += count
        elif origin == "present-internal/dxgi":
            sums["ecl_present"] += count
        else:
            raise AssertionError("unclassified fixture d3d12 event: " + line)
        sums["ecl"] += count
    orig = TOTAL_RE.search(text)
    orig_pairs = dict(p.split("=", 1) for p in orig.group(1).split())
    def repl(m):
        pairs = " ".join("%s=%d" % (k, sums[k]) for k in sums)
        pairs += " lists=" + orig_pairs["lists"]
        return "R5AUDIT total " + pairs
    text = TOTAL_RE.sub(repl, text, count=1)
    return text, removed_on12


def _cdb_for(ecl, lists, ecl_present):
    """A minimal CDB log that independently reconciles the block."""
    parts = [
        "0:000> bu ntdll!RtlExitUserProcess "
        '".printf \\"R5EXT exit=%d\\\\n\\", @ecx; g"',
        "R5EXT exit=0",
        '0:000> bp @!"D3D12Core!CCommandQueue<0>::ExecuteCommandLists"',
        '@!"D3D12Core!CCommandQueue<0>::ExecuteCommandLists"',
        "R5EXT armed",
        "R5TAIL d3d11=0 d3d12=0",
    ]
    extra = max(0, lists - ecl)  # one submission can carry several lists
    present = ecl_present
    engine = ecl - ecl_present
    for i in range(ecl):
        if i < engine:
            frame = "xrengine.exe+0x1000"
        else:
            frame = "dxgi!CDXGISwapChain::Present+0x2a"
        n = 1 + (extra if i == 0 else 0)
        parts.append("R5EXT ecl q=0 n=%x tid=0 rsp=0 lists=%x list0=0" % (n, n))
        parts.append(frame)
        parts.append("R5EXT end")
    return "\n".join(parts) + "\n"


class NativeClaimTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not os.path.isfile(os.path.join(FIXTURE_DIR, "game.log")):
            raise unittest.SkipTest("fixture %s missing" % FIXTURE_DIR)
        with open(os.path.join(FIXTURE_DIR, "game.log"), "rb") as f:
            hybrid = f.read().decode("utf-8", errors="replace")
        cls.hybrid_text = hybrid
        cls.native_text, cls.removed_on12 = _transform_native(hybrid)
        total = TOTAL_RE.search(cls.native_text)
        pairs = dict(p.split("=") for p in total.group(1).split())
        cls.ecl = int(pairs["ecl"])
        cls.lists = int(pairs["lists"])
        cls.ecl_present = int(pairs["ecl_present"])

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="native-claim-")
        self.addCleanup(shutil.rmtree, self.tmp, ignore_errors=True)
        self.log = os.path.join(self.tmp, "game.log")
        exe = os.path.join(self.tmp, "xrEngine.exe")
        with open(exe, "wb") as f:
            f.write(b"native-claim fixture exe placeholder\n")
        with open(exe, "rb") as f:
            digest = hashlib.sha256(f.read()).hexdigest()[:16]
        self.native_text = re.sub(
            r"(R5AUDIT begin v=2 mode=native exe=)[0-9a-z]+",
            lambda m: m.group(1) + digest,
            self.native_text)
        with open(self.log, "w", encoding="utf-8") as f:
            f.write(self.native_text)
        self.route = os.path.join(self.tmp, "r.route.csv")
        with open(self.route, "w", encoding="utf-8") as f:
            f.write("fixture\n")
        with open(self.route, "rb") as f:
            sha = hashlib.sha256(f.read()).hexdigest().upper()
        self.cdb = os.path.join(self.tmp, "cdb.log")
        with open(self.cdb, "w", encoding="utf-8") as f:
            f.write(_cdb_for(self.ecl, self.lists, self.ecl_present))
        self.cmd = [sys.executable, "-B", CHECK, "--log", self.log,
                    "--expect", "native", "--exit-code", "0",
                    "--route", self.route, "--expect-route-sha", sha,
                    "--no-startup", "--exe", exe,
                    "--reconcile", self.cdb]

    def run_checker(self):
        p = subprocess.run(self.cmd, capture_output=True, text=True,
                           timeout=300)
        return p.returncode, p.stdout

    def test_positive_accepts(self):
        rc, out = self.run_checker()
        self.assertEqual(rc, 0, out)
        self.assertIn("ACCEPT", out)
        self.assertIn('"check": "reconcile"', out)
        self.assertIn("native-shutdown", out)

    def test_hybrid_claimed_native_rejected(self):
        # the REAL h5 hybrid log, untouched
        log2 = os.path.join(self.tmp, "hybrid.log")
        with open(log2, "w", encoding="utf-8") as f:
            f.write(self.hybrid_text)
        self.cmd[self.cmd.index("--log") + 1] = log2
        rc, out = self.run_checker()
        self.assertEqual(rc, 1)
        self.assertIn("native-claim", out)
        self.assertIn("mode=hybrid is not native", out)

    def test_cdb_creation_rejected(self):
        with open(self.cdb, "a", encoding="utf-8") as f:
            f.write("R5EXT on12_create\n")
        rc, out = self.run_checker()
        self.assertEqual(rc, 1)
        self.assertIn("device creation", out)

    def test_cdb_no_clean_exit_rejected(self):
        with open(self.cdb, "w", encoding="utf-8") as f:
            f.write(_cdb_for(self.ecl, self.lists, self.ecl_present)
                    .replace("R5EXT exit=0\n", ""))
        rc, out = self.run_checker()
        self.assertEqual(rc, 1)
        self.assertIn("clean CDB exit", out)

    def test_unknown_submission_rejected(self):
        log2 = self.log + "2"
        with open(log2, "w", encoding="utf-8") as f:
            f.write(self.native_text.replace(
                "R5AUDIT end",
                "R5AUDIT row mystery_bg 3\nR5AUDIT end", 1))
        self.cmd[self.cmd.index("--log") + 1] = log2
        rc, out = self.run_checker()
        self.assertEqual(rc, 1)
        self.assertIn("unknown-row", out)

    def test_removed_required_row_rejected(self):
        log2 = self.log + "3"
        with open(log2, "w", encoding="utf-8") as f:
            f.write(re.sub(r"R5AUDIT row occq \d+\n", "",
                           self.native_text))
        self.cmd[self.cmd.index("--log") + 1] = log2
        rc, out = self.run_checker()
        self.assertEqual(rc, 1)
        self.assertIn("missing-row", out)
        self.assertIn("occq", out)

    def test_missing_shutdown_rejected(self):
        log2 = self.log + "4"
        with open(log2, "w", encoding="utf-8") as f:
            f.write(self.native_text.replace("R5AUDIT end rows=12", "")
                    .replace("R5NATIVE end presents=544 retired=544", ""))
        self.cmd[self.cmd.index("--log") + 1] = log2
        rc, out = self.run_checker()
        self.assertEqual(rc, 1)
        self.assertIn("native-shutdown", out)

    def test_dropped_records_rejected(self):
        log2 = self.log + "5"
        with open(log2, "w", encoding="utf-8") as f:
            f.write(self.native_text.replace("dropped=0", "dropped=2", 1))
        self.cmd[self.cmd.index("--log") + 1] = log2
        rc, out = self.run_checker()
        self.assertEqual(rc, 1)
        self.assertIn("dropped", out)

    def test_uncategorized_submission_rejected(self):
        log2 = self.log + "6"
        with open(log2, "w", encoding="utf-8") as f:
            f.write(self.native_text.replace(
                "R5AUDIT end",
                "R5AUDIT ev d3d12 ExecuteCommandLists game q0 main outside "
                "untagged 1 -\nR5AUDIT end", 1))
        self.cmd[self.cmd.index("--log") + 1] = log2
        rc, out = self.run_checker()
        self.assertEqual(rc, 1)
        self.assertIn("unattributed-submission", out)

    def test_translated_d3d11_rejected(self):
        log2 = self.log + "7"
        with open(log2, "w", encoding="utf-8") as f:
            f.write(self.native_text.replace(
                "R5AUDIT end",
                "R5AUDIT ev d3d11ctx DrawIndexed game imm main outside "
                "engine 1 -\nR5AUDIT end", 1))
        self.cmd[self.cmd.index("--log") + 1] = log2
        rc, out = self.run_checker()
        self.assertEqual(rc, 1)
        self.assertIn("translated D3D11 work", out)


if __name__ == "__main__":
    unittest.main()
