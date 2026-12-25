"""python -m unittest (из папки OrangePi). Железо и порты не нужны."""
import unittest

import proto
from brain import Brain
from stm32_emu import Robot
from web import Control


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
                for body in proto.Parser().feed(self.robot.telemetry()):
                    self.brain.receive(body, self.ms / 1000)
                self.brain.tick(self.ms / 1000)
            for body in self.rx.feed(bytes(self.wire)):
                self.robot.frame_in(body, self.ms)
            self.wire.clear()
            self.robot.update(self.ms)

    def test_protocol_vectors(self):
        self.assertEqual(proto.crc8(b"123456789"), 0xF4)
        self.assertEqual(proto.frame("17,H,1"), b"$17,H,1*C7\n")
        self.assertEqual(list(proto.Parser().feed(b"xx$17,H,1*C8\n")), [])

    def test_pir_telemetry(self):
        self.robot.command("pir", 0)
        body = next(proto.Parser().feed(self.robot.telemetry()))
        self.assertEqual(proto.parse_telemetry(body).pir, 1)
        self.assertIsNone(proto.parse_telemetry("0,T,0,0,0,0,0,-,0").pir)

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

    def test_web_stop_needs_release(self):
        control, n = Control(), iter(range(100))

        def page(speed, stop=False):
            msg = {"id": "a", "n": next(n), "l": speed, "r": speed, "stop": stop}
            control.apply(self.brain, msg, self.ms / 1000)
            self.run_ms(100)

        self.run_ms(300)
        page(500)
        self.assertEqual(self.robot.wheels, (500, 500))
        page(500, stop=True)
        page(500)
        self.assertEqual(self.robot.wheels, (0, 0))
        page(0)
        page(500)
        self.assertEqual(self.robot.wheels, (500, 500))
        self.run_ms(600)  # страница пропала
        self.assertEqual(self.robot.wheels, (0, 0))


if __name__ == "__main__":
    unittest.main()
