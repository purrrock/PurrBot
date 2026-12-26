import unittest

from brain import Brain
from cat_ai import Obs
from find_cat import HOLD_S, FindCat
from play import Play
from proto import Telemetry, parse_telemetry
from sim import World


class FindTest(unittest.TestCase):
    def test_single_frame_is_not_enough(self):
        ai = FindCat()
        ai.update(0, Obs(cat=(0.0, 1.0)))
        self.assertNotEqual(ai.update(2, Obs()).state, "found")

    def test_found_stops(self):
        ai = FindCat()
        for i in range(20):
            act = ai.update(i * 0.05, Obs(cat=(0.0, 1.0)))
        self.assertEqual((act.state, act.left, act.right), ("found", 0, 0))

    def test_two_slow_frames_are_enough(self):
        ai = FindCat()
        act = None
        for i in range(10):  # один кадр держат 0,45 с — этого мало
            act = ai.update(i * 0.05, Obs(cat=(0.0, 1.2)))
        self.assertNotEqual(act.state, "found")
        self.assertEqual(ai.update(2.0, Obs(cat=(0.0, 1.2))).state, "found")

    def test_long_gap_starts_over(self):
        ai = FindCat()
        ai.update(0.0, Obs(cat=(0.0, 1.2)))
        late = ai.update(HOLD_S + 1, Obs(cat=(0.0, 1.2)))
        self.assertNotEqual(late.state, "found")

    def test_pir_wakes_play(self):
        brain = Brain(lambda b: None, log=lambda s: None)
        brain.finder = Play()
        brain.finder.finder = None
        brain.telemetry = Telemetry(0, 0, 0, 0, 0, "O", 0, 1)
        brain._find(4.0)
        self.assertEqual(brain.finder.ai.state, "search")

    def test_lifted_pauses_mode(self):
        sent = bytearray()
        brain = Brain(sent.extend, log=lambda s: None)
        brain.finder = FindCat()
        brain.telemetry = Telemetry(0, 0, 0, 0, 0, "-", 0, 0, posture=1)
        brain.move = (400, 400, 5.0)
        brain._find(1.0)
        self.assertIsNone(brain.move)
        self.assertIsNotNone(brain.finder)

    def test_ir_field_and_manual_cancel(self):
        self.assertEqual(parse_telemetry("0,T,0,0,0,0,0,-,0,0,5").ir, 5)
        brain = Brain(lambda b: None, log=lambda s: None)
        brain.finder = FindCat()
        brain.stop()
        self.assertIsNone(brain.finder)

    def test_page_commands(self):
        from web import Control, parse
        from stm32_emu import Robot
        from proto import Parser
        sent, log = bytearray(), []
        brain = Brain(sent.extend, log=lambda s: None)
        msg = parse(b'{"id":"a","n":1,"l":0,"r":0,"cmd":"squeak"}')
        Control().apply(brain, msg, 0)
        robot = Robot(log=log.append)
        for body in Parser().feed(bytes(sent)):
            robot.frame_in(body, 0)
        self.assertIn("звук 1", log)

    def test_wide_lens(self):
        try:
            from vision import locate
        except ImportError:
            self.skipTest("нет OpenCV")
        import math
        bearing, _ = locate((0, 0, 0.001, 100, 1), 640)
        self.assertAlmostEqual(math.degrees(bearing), 80, places=1)

    def test_play_finds_waits_plays_and_searches_again(self):
        from play import Play
        game = Play()
        step = lambda a, b, cat: [game.update(a + i * 0.05, Obs(cat=cat(i * 0.05)))
                                  for i in range(int((b - a) / 0.05))]
        step(0, 3, lambda t: (0.0, 1.5))
        self.assertIsNone(game.finder)
        self.assertEqual(game.ai.state, "sleep")  # неподвижного не будим
        step(3, 6, lambda t: (0.0, 1.5 - 0.3 * t))
        self.assertNotEqual(game.ai.state, "sleep")
        step(6, 70, lambda t: None)
        self.assertIsNotNone(game.finder)

    def test_play_in_sim(self):
        states = set()
        for seed in range(5):
            world = World(seed, play=True)
            while world.t < 600:
                world.step()
                states.add(world.action.state)
        self.assertTrue({"look", "tease", "turn", "dash"} <= states, states)

    def test_web_sim(self):
        import json
        import threading
        import urllib.request
        import simweb
        session = simweb.Session(seed=1)
        server = simweb.make_server(session, 0)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        url = f"http://127.0.0.1:{server.server_address[1]}"
        try:
            request = urllib.request.Request(
                url + "/cmd", b'{"mode":"play","cat":[0.5,0.5]}',
                {"Content-Type": "application/json"})
            urllib.request.urlopen(request, timeout=5).close()
            session.step()
            with urllib.request.urlopen(url + "/state", timeout=5) as reply:
                state = json.load(reply)
        finally:
            server.shutdown()
            server.server_close()
        self.assertEqual((state["mode"], state["cat"]), ("play", [0.5, 0.5]))

    def test_find_again_in_sim(self):
        world = World(1, find=True)

        def search():
            end = world.t + 185
            while world.t < end:
                world.step()
                if world.action.state in ("found", "failed"):
                    break
            return world.action.state

        self.assertEqual(search(), "found")
        world.cat.held, world.cat.x, world.cat.y = True, 0.5, 0.4
        place = world.x, world.y
        world.find()
        self.assertEqual((world.x, world.y), place)
        world.step()
        self.assertNotEqual(world.action.state, "found")
        self.assertEqual(search(), "found")

    def test_search_in_sim(self):
        found = 0
        for seed in range(10):
            world = World(seed, find=True)
            while world.t < 185 and not (world.action and world.action.state in ("found", "failed")):
                world.step()
            found += world.action.state == "found"
        print("найдено", found, "из 10")
        self.assertGreaterEqual(found, 7)


if __name__ == "__main__":
    unittest.main()
