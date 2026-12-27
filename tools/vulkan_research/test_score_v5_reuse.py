"""Revision 11: R4 runs of the older exe count only if the new r4-a writes the same dump bytes.
Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker C
"""
import json
import unittest
from pathlib import Path

import score_v5 as s
import test_score_v5 as base

OLDER = ("r4-b", "sunless", "nograss")


class Reuse(base.Score):
    def exe(self, run, value):
        path = self.root / run / "hashes.json"
        entries = json.loads(path.read_text())
        next(e for e in entries if e["Path"] == "x.exe")["Hash"] = value
        path.write_text(json.dumps(entries))

    def older(self, *runs):
        for run in runs or OLDER:
            self.exe(run, "oldexe")

    def refused(self, word):
        code, message = self.run_score()
        self.assertEqual(code, 2, message)
        self.assertIn(word, message)

    def test_identical_dumps_let_the_older_runs_count(self):
        self.older()
        code, report = self.run_score()
        self.assertEqual(code, 0, report["failures"] if code == 1 else report)
        self.assertEqual(report["older_exe_runs"], sorted(OLDER))

    def test_one_different_byte_is_refused(self):
        self.older()
        path = next((self.root / "r4-b" / "dump").glob("*pre_present*"))
        data = bytearray(path.read_bytes())
        data[-1] ^= 1
        path.write_bytes(bytes(data))
        self.refused("not byte-identical")

    def test_another_set_of_files_is_refused(self):
        self.older()
        (self.root / "r4-b" / "dump" / "extra.raw").write_bytes(b"x")
        self.refused("same dump files")

    def test_older_runs_need_the_older_r4_b(self):
        self.older("sunless")
        self.refused("r4-b must be its run too")

    def test_only_the_named_older_exe(self):
        self.exe("r4-b", "thirdexe")
        self.refused("r4-b: exe differs")

    def test_vulkan_and_r4_a_need_the_frozen_exe(self):
        self.older()
        self.exe("vk", "oldexe")
        self.refused("vk: exe differs")
        self.exe("r4-a", "oldexe")
        self.refused("r4-a: not the frozen exe")

    def test_new_r4_runs_need_no_identity(self):
        (self.root / "r4-b" / "dump" / "extra.raw").write_bytes(b"x")
        self.assertEqual(self.run_score()[0], 0)

    def test_an_empty_exe_hash_is_refused(self):
        limits = json.loads(s.LIMITS.read_text())
        limits["release_exe_sha256"] = ""
        s.LIMITS.write_text(json.dumps(limits))
        self.refused("no release exe hash")

    def test_the_committed_limits_name_the_older_exe(self):
        limits = json.loads(Path(__file__).with_name("v5_r4_limits.json").read_text())
        self.assertIn("release_exe_sha256", limits)
        self.assertEqual(len(limits["reused_r4_exe_sha256"]), 64)


for name in [n for n in vars(base.Score) if n.startswith("test_")]:
    setattr(Reuse, name, None)

if __name__ == "__main__":
    unittest.main()
