import math
import tempfile
import unittest
from pathlib import Path

import sim
from mapper import CELL, PULSE, Mapper


class MapperTest(unittest.TestCase):
    def test_odometry_and_wall(self):
        m = Mapper()
        m.move(10, 10, 0.0)
        self.assertAlmostEqual(m.x, 10 * PULSE)
        m.tof([None, 0.52, None])
        m.flush()
        self.assertGreater(m.grid[(math.floor((m.x + 0.52) / CELL), 0)], 0)

    def test_same_object_merges(self):
        m = Mapper()
        m.see("Sock", 0, 1.0)
        m.see("Sock", 0, 1.1)
        self.assertEqual(len(m.objects), 1)

    def test_save_load_delete(self):
        with tempfile.TemporaryDirectory() as d:
            path = Path(d) / "map.json"
            m = Mapper()
            m.load(path)
            m.tof([None, 0.5, None])
            m.flush()
            m.save()
            again = Mapper()
            again.load(path)
            self.assertEqual((again.grid, again.objects), (m.grid, m.objects))
            self.assertTrue(again.seen)
            path.unlink()
            again.save()
            self.assertFalse(again.grid)

    def test_missing_object_is_forgotten(self):
        m = Mapper()
        m.frame([("Sock", 0, 0.6)])
        for _ in range(7):
            m.frame([])
        self.assertTrue(m.objects)
        m.frame([])
        self.assertFalse(m.objects)

    def test_explore_builds_map(self):
        w = sim.World(seed=1, explore=True, items=[[2.5, 2.0, "Sock"]])
        for _ in range(int(120 / sim.DT)):
            w.step()
        self.assertGreater(len(w.mapper.grid), 500)
        self.assertTrue(w.mapper.objects)


if __name__ == "__main__":
    unittest.main()
