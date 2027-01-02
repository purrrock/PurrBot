import unittest

import proto
from brain import Brain
from stm32_emu import Robot


class GoalTest(unittest.TestCase):
    def setUp(self):
        self.robot = Robot(0, guard=False, log=lambda *a: None)
        self.sent = []
        self.brain = Brain(self.send, log=lambda *a: None)
        self.ms = 0
        self.parser = proto.Parser()
        self.run_for(0.2)

    def send(self, data):
        for body in proto.Parser().feed(data):
            self.sent.append(body.split(",")[1])
            self.robot.frame_in(body, self.ms)

    def run_for(self, seconds):
        for _ in range(int(seconds * 100)):
            self.ms += 10
            self.robot.update(self.ms)
            if self.ms % 50 == 0:
                for body in self.parser.feed(self.robot.telemetry()):
                    self.brain.receive(body, self.ms / 1000)
            self.brain.tick(self.ms / 1000)

    def test_turn(self):
        self.brain.command("turn -90", self.ms / 1000)
        self.run_for(2)
        t = self.brain.telemetry
        self.assertEqual((t.goal_status, t.goal_done), (proto.GOAL_DONE, -90))
        self.assertEqual(t.yaw, -9000)
        self.assertEqual(self.sent.count("R"), 1)

    def test_go_until_obstacle(self):
        self.brain.command("go 9999", self.ms / 1000)
        self.run_for(1)
        self.robot.command("ic", self.ms)
        self.run_for(0.3)
        self.assertEqual(self.brain.telemetry.goal_status, proto.GOAL_BLOCKED)

    def test_no_blind_reverse(self):
        self.brain.command("go -9999", self.ms / 1000)
        self.run_for(0.3)
        self.assertEqual(self.brain.telemetry.goal_status, proto.GOAL_REJECTED)
        self.assertIsNone(self.robot.source)

    def test_tof_and_version(self):
        self.robot.tof = [350, 2000, None]
        self.run_for(0.2)
        t = self.brain.telemetry
        self.assertEqual((t.version, t.tof), (proto.VERSION, (350, 2000, None)))

    def test_other_version_is_reported_once(self):
        log = []
        brain = Brain(lambda data: None, log=log.append)
        body = "0,T,0,0,0,0,0,-,0,0,0,0,-,0,0,0,0,0,99,1,2,3,4"
        brain.receive(body, 0.0)
        brain.receive(body, 0.1)
        self.assertEqual(len(log), 1)
        self.assertIn("обновите программу", log[0])
        self.assertIsNone(brain.telemetry)

    def test_search_turns_by_goal(self):
        self.brain.camera = type("Cam", (), {"explore": False})()
        self.brain.find(self.ms / 1000)
        self.run_for(6)
        self.assertGreaterEqual(self.sent.count("R"), 2)
        self.assertEqual(self.robot.goal_status, proto.GOAL_DONE)


if __name__ == "__main__":
    unittest.main()
