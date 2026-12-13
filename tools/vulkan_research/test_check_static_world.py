"""N3 fixed-camera log rejection controls. GPT-6.3 Astra (Codex)."""
import unittest

from check_static_world import check_log

META = {"geometry": "abcd", "materials": "ef01", "visuals": 6, "draws": 3,
        "terrain": 1, "default": 2, "structural": 2, "unsupported": 1,
        "vbs": 2, "ibs": 1, "bytes": 256, "triangles": 4}

LOG = """R5VK requested=renderer_r5_vk mode=game
validation layer VK_LAYER_KHRONOS_validation
R5VK game ready hwnd=001 slots=2 validation=1
R5VK game first UI present
27265 objects are successfully loaded
Game test is successfully loaded from file
R5VK level_Load level=l01_escape bytes=5588481 frame=12
R5VK world source geometry=abcd materials=ef01 warnings=0
R5VK world selection visuals=6 draws=3 terrain=1 default=2 structural=2 unsupported=1
R5VK world staged generation=1 vbs=2 ibs=1 bytes=256
R5VK world recorded generation=1 extent=2560x1440 draws=3 triangles=4 slot=1 serial=13
R5VK world presented generation=1 serial=13
R5VK game deliberate stop boundary=Render->level_Load
R5VK world unloaded generation=1
R5VK game teardown begun=14 presented=14 swapchainsCreated=1 swapchainsDestroyed=1 validationErrors=0 validationWarnings=0
R5VK game exit=0
"""


class StaticLog(unittest.TestCase):
    def test_log(self):
        self.assertEqual(check_log(LOG, META, 2560, 1440)["serial"], 13)

    def test_rejections(self):
        for old, new in [
            ("geometry=abcd", "geometry=ef01"), ("terrain=1", "terrain=0"),
            ("bytes=256", "bytes=128"), ("triangles=4", "triangles=3"),
            ("presented generation=1 serial=13", "presented generation=1 serial=12"),
            ("extent=2560", "extent=1920"), ("presented=14", "presented=13"),
            ("unloaded generation=1", "unloaded generation=2"),
            ("swapchainsDestroyed=1", "swapchainsDestroyed=0"),
            ("validationWarnings=0", "validationWarnings=1"),
            ("validation=1", "validation=0"), ("game exit=0", "game exit=4"),
            ("R5VK world recorded", "R5VK world staged\nR5VK world recorded"),
            ("R5VK world presented", "CHW::DestroyDevice\nR5VK world presented"),
        ]:
            with self.subTest(old=old), self.assertRaises(ValueError):
                check_log(LOG.replace(old, new), META, 2560, 1440)


if __name__ == "__main__":
    unittest.main()
