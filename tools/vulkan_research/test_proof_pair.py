"""Offline negative controls against the actual private opaque pair."""
import json
from pathlib import Path
import sys
import unittest

from verify_proof import HERE, ROOT, match_stages, parse, recompile, sha


COLD = WARM = None


class ProofControls(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if COLD is None:
            raise unittest.SkipTest("supply the private cold and warm directories")
        cls.stages = json.loads((HERE / "opaque_proof.json").read_text())["stages"]
        cls.codes = [s["dxbc"] for s in cls.stages]
        cls.cold = (COLD / "draw.bin.provenance").read_text()
        cls.warm = (WARM / "draw.bin.provenance").read_text()

    def check(self, text):
        match_stages(parse(text, True, self.codes), self.stages)

    def test_baseline(self):
        self.check(self.warm)
        self.assertEqual(parse(self.cold, False, self.codes), self.stages)

    def test_alias(self):
        # The second real VS compiles to the same bytes. Substitution must still fail.
        alias = "r3/deffer_base_bump_d-hq.vs"
        recompile(dict(self.stages[0], source=alias))
        swapped = self.warm.replace("deffer_impl_flat_d", "deffer_base_bump_d-hq", 2)
        swapped = swapped.replace(self.stages[0]["sha256"], sha((ROOT / alias).read_bytes()), 1)
        with self.assertRaisesRegex(ValueError, "shader provenance mismatch"):
            self.check(swapped)

    def test_wrong_macro(self):
        with self.assertRaisesRegex(ValueError, "shader provenance mismatch"):
            self.check(self.warm.replace("SMAP_size\t3072", "SMAP_size\t2048", 1))

    def test_wrong_preprocessing(self):
        with self.assertRaisesRegex(ValueError, "shader provenance mismatch"):
            self.check(self.warm.replace(self.stages[0]["preprocessed"], "0" * 64, 1))

    def test_invalid_records(self):
        for before, after in [("vs_5_0", "ps_5_0"), ("hit\t", "miss\t"),
                              (self.codes[0], self.codes[1]), ("vkproof1", "vkproof0"),
                              (self.stages[0]["includes"][0][-1], "0" * 64),
                              ("preprocessed\t", "omitted\t")]:
            with self.subTest(field=before), self.assertRaises(ValueError):
                self.check(self.warm.replace(before, after, 1))
        with self.assertRaisesRegex(ValueError, "compiler identity"):
            self.check("")


if __name__ == "__main__":
    COLD, WARM = map(Path, sys.argv[1:])
    unittest.main(argv=sys.argv[:1])
