import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from isolation import layout


class PhysicalCoreSelection(unittest.TestCase):
    def test_two_cores(self):
        self.assertEqual(layout({0, 1}, {0: {0}, 1: {1}}), (1, {1}, {0}))

    def test_two_cores_four_threads(self):
        groups = {0: {0, 1}, 1: {0, 1}, 2: {2, 3}, 3: {2, 3}}
        self.assertEqual(layout(set(groups), groups), (2, {2, 3}, {0, 1}))
        with self.assertRaises(ValueError):
            layout(set(groups), groups, 1)

    def test_one_core_two_threads(self):
        with self.assertRaises(ValueError):
            layout({0, 1}, {0: {0, 1}, 1: {0, 1}})


if __name__ == "__main__":
    unittest.main()
