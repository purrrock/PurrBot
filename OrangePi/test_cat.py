import random
import unittest

from cat_ai import SCENARIOS, CatAI, Obs
from find_cat import FindCat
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

    def test_stall_backs_off_then_turns(self):
        ai = CatAI(rng=random.Random(1))
        ai.enter("dash", 0, 5)
        ai.active_at = ai.play_from = 0
        ahead = ai.update(0.0, Obs())
        self.assertGreater(ahead.left + ahead.right, 0)
        out = run(ai, 0.05, 1.0, lambda t: Obs(stall=int(t < 0.2)))
        self.assertEqual((out[0].state, out[0].left, out[0].right), ("unstick", -400, -400))
        self.assertEqual(out[-1].state, "escape")

    def test_repeated_stall_gives_up(self):
        ai = CatAI(rng=random.Random(1))
        ai.enter("dash", 0, 5)
        ai.active_at = ai.play_from = 0
        for i in range(3):
            ai.update(i * 2.0, Obs(stall=1))
            ai.update(i * 2.0 + 0.05, Obs())
        self.assertEqual(ai.state, "sleep")
        self.assertGreater(ai.awake_at, 60)

    def test_find_backs_off_on_stall(self):
        finder = FindCat(rng=random.Random(1))
        finder.enter("drive", 0, 5)
        finder.start = 0
        finder.update(0.0, Obs())
        act = finder.update(0.05, Obs(stall=1))
        self.assertEqual((act.state, act.left, act.right), ("unstick", -400, -400))
        self.assertEqual(finder.update(0.7, Obs()).state, "turn")

    def test_long_run_stays_in_room(self):
        for scenario in (*SCENARIOS, "mix"):
            world = World(seed=3, scenario=scenario)
            while world.t < 900:
                world.step()
                self.assertFalse(blocked(world.x, world.y, 0.09), scenario)

    def awake(self, scenario):
        """Кот шевелится перед камерой, потом замирает по центру."""
        ai = CatAI(rng=random.Random(1), scenario=scenario)
        out = run(ai, 0, 2, lambda t: Obs(cat=(0.0, 1.8 - 0.3 * t)))
        return ai, out

    def test_ambush_hides_wags_and_dashes_on_pir(self):
        ai, out = self.awake("ambush")
        out += run(ai, 2, 8, lambda t: Obs())
        states = [a.state for a in out]
        self.assertIn("hide", states)
        self.assertEqual((ai.state, out[-1].left, out[-1].right, out[-1].tail),
                         ("lurk", 0, 0, 2))
        out = run(ai, 10, 0.1, lambda t: Obs(pir=1))
        self.assertEqual(out[0].state, "dash")
        self.assertGreater(out[0].left + out[0].right, 0)  # вперёд, от кота сзади

    def test_ambush_looks_around_if_nobody_came(self):
        ai, _ = self.awake("ambush")
        out = run(ai, 2, 22, lambda t: Obs())
        self.assertIn("search", [a.state for a in out])

    def test_curious_squeaks_once_and_backs_off(self):
        ai = CatAI(rng=random.Random(1), scenario="curious")
        out = run(ai, 0, 6, lambda t: Obs(cat=(0.0, max(1.0, 1.8 - 0.3 * t))))
        states = [a.state for a in out]
        self.assertLess(states.index("gaze"), states.index("back"))
        gaze = [a for a in out if a.state == "gaze"]
        self.assertEqual(sum(a.squeak for a in gaze), 1)
        self.assertTrue(all((a.left, a.right) == (0, 0) for a in gaze))
        self.assertTrue(all(a.left == a.right < 0 for a in out if a.state == "back"))
        self.assertTrue(all(a.left + a.right <= 0 for a in out))  # к коту не едет

    def test_mix_uses_every_scenario(self):
        ai = CatAI(rng=random.Random(2), scenario="mix")
        picked = set()
        for _ in range(100):
            ai._pick()
            picked.add(ai.scenario)
        self.assertEqual(picked, set(SCENARIOS))


if __name__ == "__main__":
    unittest.main()
