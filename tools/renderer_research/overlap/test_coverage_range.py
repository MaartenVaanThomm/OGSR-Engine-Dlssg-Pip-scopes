import unittest

from coverage_range import check


class CoverageTests(unittest.TestCase):
    def test_reference(self):
        message = ("draw ordinal 8, view 0, GS bytes 0\n"
                   "depth: changed pixels 15, original changed pixels 15, mismatched bytes 0\n")
        self.assertEqual(check(message, 11, [8], 0, False), [15])
        for bad in (message * 2, message.replace("pixels 15", "pixels 0"),
                    message.replace("view 0", "view 1"), message + "D3D11 error: bad"):
            with self.assertRaises(ValueError):
                check(bad, 11, [8], 0, False)

    def test_omission(self):
        fault = """D3D12 GPU-based validation enabled (exclude from timing)
draw ordinal=36 view=1 GS bytes=0
depth: changed pixels=14 mismatched bytes=0
draw ordinal=37 view=1 GS bytes=0
depth: changed pixels=0 mismatched bytes=43
iterations completed=0/1 final fence=2
replay failed: velocity output mismatch
D3D12 final queue errors=no
"""
        self.assertEqual(check(fault, 12, [36, 37], 1, True), [14, 0])
        for old, new in (("fence=2", "fence=1"), ("errors=no", "errors=yes"),
                         ("bytes=43", "bytes=0"), ("ordinal=36", "ordinal=37"),
                         ("velocity output mismatch", "setup failed"), ("pixels=14", "pixels=0")):
            with self.assertRaises(ValueError):
                check(fault.replace(old, new), 12, [36, 37], 1, True)
