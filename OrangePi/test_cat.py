import random
import unittest

from cat_ai import CatAI, Obs
from sim import World, blocked


def run(ai, start, seconds, obs):
    actions = []
    for i in range(int(seconds / 0.05)):
        actions.append(ai.update(start + i * 0.05, obs(i * 0.05)))
    return actions


class CatAITest(unittest.TestCase):
    def test_sleeping_cat_is_left_alone(self):
        out = run(CatAI(), 0, 60, lambda t: Obs(cat=(0.0, 1.0)))
        self.assertTrue(all(a.state == "sleep" and not a.squeak for a in out))

    def test_wakes_flees_and_sleeps_in_quiet_hours(self):
        ai = CatAI(rng=random.Random(1))
        run(ai, 0, 3, lambda t: Obs(cat=(0.0, 1.5 - 0.3 * t)))
        self.assertNotEqual(ai.state, "sleep")
        out = run(ai, 3, 5, lambda t: Obs(cat=(0.0, 0.4)))
        self.assertTrue({"turn", "caught"} & {a.state for a in out})
        out = run(ai, 8, 1, lambda t: Obs(cat=(0.0, 0.4), quiet=True))
        self.assertEqual((out[-1].state, out[-1].left, out[-1].right), ("sleep", 0, 0))

    def test_long_run_stays_in_room(self):
        world = World(seed=3)
        while world.t < 900:
            world.step()
            self.assertFalse(blocked(world.x, world.y, 0.09))


if __name__ == "__main__":
    unittest.main()
