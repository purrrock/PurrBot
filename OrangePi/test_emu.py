"""python -m unittest (из папки OrangePi). Железо и порты не нужны."""
import unittest

import proto
from brain import Brain
from stm32_emu import Robot


class LinkTest(unittest.TestCase):
    def setUp(self):
        self.robot = Robot(log=lambda s: None)
        self.wire = bytearray()
        self.brain = Brain(self.wire.extend, log=lambda s: None)
        self.rx = proto.Parser()
        self.ms = 0

    def run_ms(self, duration, brain_alive=True):
        for _ in range(duration // 10):
            self.ms += 10
            if brain_alive:
                self.brain.tick(self.ms / 1000)
            for body in self.rx.feed(bytes(self.wire)):
                self.robot.frame_in(body, self.ms)
            self.wire.clear()
            self.robot.update(self.ms)

    def test_protocol_vectors(self):
        self.assertEqual(proto.crc8(b"123456789"), 0xF4)
        self.assertEqual(proto.frame("17,H,1"), b"$17,H,1*C7\n")
        self.assertEqual(list(proto.Parser().feed(b"xx$17,H,1*C8\n")), [])

    def test_drive_and_auto_stop(self):
        self.run_ms(300)
        self.brain.command("w 1", self.ms / 1000)
        self.run_ms(500)
        self.assertEqual(self.robot.wheels, (400, 400))
        self.run_ms(700)
        self.assertEqual(self.robot.wheels, (0, 0))

    def test_silence_restart_failed(self):
        self.run_ms(300)
        self.assertEqual(self.robot.guard.state, "ok")
        self.brain.command("w 10", self.ms / 1000)
        self.run_ms(300)
        self.run_ms(600, brain_alive=False)
        self.assertEqual(self.robot.wheels, (0, 0))
        self.run_ms(1500, brain_alive=False)
        self.assertEqual(self.robot.guard.state, "silent")
        self.run_ms(28_100, brain_alive=False)
        self.assertFalse(self.robot.powered)
        self.run_ms(500_000, brain_alive=False)
        self.assertEqual(self.robot.guard.state, "failed")

    def test_shutdown(self):
        self.run_ms(300)
        self.brain.send("H", 0)
        self.run_ms(21_000, brain_alive=False)
        self.assertEqual(self.robot.guard.state, "off")


if __name__ == "__main__":
    unittest.main()
