import unittest
from yard_images import sample


class TestImages(unittest.TestCase):
    def test_exact_and_faults(self):
        image = bytes(range(256))
        self.assertEqual(len(sample(image,image,8,8)),64)
        for a,b in [(image, image[:-1]+bytes([0])), (image[:-1], image[:-1]), (bytes(256),bytes(256))]:
            with self.assertRaises(ValueError):
                sample(a,b,8,8)
