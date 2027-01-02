import unittest

import sim


class ExploreTest(unittest.TestCase):
    def test_finds_items_and_cat_sleeps(self):
        items = [[0.4, 0.4, "Sock"], [3.6, 2.6, "Toy"]]
        w = sim.World(1, explore=True, items=items)
        while w.t < 600:
            w.step()
        self.assertTrue({"Sock", "Toy"} <= {i["name"] for i in w.journal.items})
        self.assertEqual((w.cat.mood, w.cat.x, w.cat.y), ("sleep", 3.7, 2.0))


if __name__ == "__main__":
    unittest.main()
