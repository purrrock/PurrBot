import math
import unittest

import sim


class ExploreTest(unittest.TestCase):
    def test_finds_items_and_cat_sleeps(self):
        items = [[0.4, 0.4, "Sock"], [5.6, 0.7, "Toy"]]
        w = sim.World(1, explore=True, items=items)
        while w.t < 600:
            w.step()
        self.assertTrue({"Sock", "Toy"} <= {i["name"] for i in w.journal.items})
        self.assertEqual((w.cat.mood, w.cat.x, w.cat.y), ("sleep", 5.5, 1.0))

    def test_does_not_loop(self):
        """Щели за мебелью недоступны: робот не должен застревать возле них."""
        w = sim.World(5, explore=True)
        anchor, since, worst = (w.x, w.y), 0.0, 0.0
        while w.t < 600:
            w.step()
            if math.dist(anchor, (w.x, w.y)) > 0.4:
                anchor, since = (w.x, w.y), w.t
            worst = max(worst, w.t - since)
        self.assertLess(worst, 90)


if __name__ == "__main__":
    unittest.main()
