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

    def test_imu_telemetry(self):
        t = proto.parse_telemetry("0,T,0,0,0,0,0,-,0,0,0,1,-9000")
        self.assertEqual((t.posture, t.yaw), (1, -9000))
        self.assertIsNone(proto.parse_telemetry("0,T,0,0,0,0,0,-,0,0,0,0,-").yaw)
        old = proto.parse_telemetry("0,T,0,0,0,0,0,-,0,0,0")
        self.assertEqual((old.posture, old.yaw), (0, None))

    def test_lifted_stops_and_does_not_resume(self):
        self.run_ms(300)
        self.brain.command("w 10", self.ms / 1000)
        self.run_ms(300)
        self.robot.command("up", self.ms)
        self.assertEqual(self.robot.wheels, (0, 0))
        self.run_ms(300)
        self.assertEqual(self.brain.telemetry.posture, 1)
        self.robot.command("up", self.ms)  # поставили
        self.run_ms(300)
        self.assertEqual(self.robot.wheels, (0, 0))

    def test_web_lifted_needs_release(self):
        control, n = Control(), iter(range(100))

        def page(speed):
            msg = {"id": "a", "n": next(n), "l": speed, "r": speed, "stop": False}
            control.apply(self.brain, msg, self.ms / 1000)
            self.run_ms(100)

        self.run_ms(300)
        self.robot.command("flip", self.ms)
        self.run_ms(100)
        page(500)
        self.robot.command("flip", self.ms)
        self.run_ms(100)
        page(500)
        self.assertEqual(self.robot.wheels, (0, 0))
        page(0)
        page(500)
        self.assertEqual(self.robot.wheels, (500, 500))

    def test_stall_blocks_same_direction(self):
        self.run_ms(300)
        self.brain.command("w 10", self.ms / 1000)
        self.run_ms(300)
        self.robot.command("st", self.ms)
        self.run_ms(300)
        self.assertEqual(self.robot.wheels, (0, 0))
        self.assertEqual(self.brain.telemetry.stall, 1)
        self.brain.command("s 1", self.ms / 1000)
        self.run_ms(300)
        self.assertEqual(self.robot.wheels, (-400, -400))
        self.assertEqual(self.brain.telemetry.stall, 0)

    def test_longest_telemetry_fits_frame(self):
        body = "255,T,3,1,65535,4294967295,4294967295,O,1,1,7,3,-17999,1,1"
        self.assertEqual(list(proto.Parser().feed(proto.frame(body))), [body])
        self.assertLessEqual(len(proto.frame(body)), proto.MAX_FRAME)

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

    def test_tail_frame(self):
        self.assertEqual(list(proto.Parser().feed(proto.frame("5,W,1"))), ["5,W,1"])
        self.run_ms(300)
        self.brain.command("t 1 1", self.ms / 1000)
        self.run_ms(800)
        self.assertEqual(self.robot.tail, proto.TAIL_WAG)
        self.run_ms(500)
        self.assertEqual(self.robot.tail, proto.TAIL_STILL)

    def test_remote_and_bumper_keep_tail(self):
        self.run_ms(300)
        self.brain.command("t 1 10", self.ms / 1000)
        self.run_ms(300)
        self.robot.command("r", self.ms)
        for _ in range(8):
            self.run_ms(100)
            self.assertEqual(self.robot.tail, proto.TAIL_WAG)
        self.assertEqual(self.robot.source, "R")
        self.robot.command("bl", self.ms)
        for _ in range(15):  # вся реакция на удар
            self.run_ms(100)
            self.assertEqual(self.robot.tail, proto.TAIL_WAG)

    def test_tail_stops_without_brain_and_on_stop(self):
        self.run_ms(300)
        self.brain.command("t 2 10", self.ms / 1000)
        self.run_ms(300)
        self.run_ms(600, brain_alive=False)
        self.assertEqual(self.robot.tail, proto.TAIL_STILL)
        self.run_ms(300)
        self.assertEqual(self.robot.tail, proto.TAIL_FLICK)
        self.brain.command("x", self.ms / 1000)
        self.run_ms(100)
        self.assertEqual(self.robot.tail, proto.TAIL_STILL)

    def test_shutdown(self):
        self.run_ms(300)
        self.brain.send("H", 0)
        self.run_ms(21_000, brain_alive=False)
        self.assertEqual(self.robot.guard.state, "off")

    def test_terminal_hold(self):
        robot = Robot(0, guard=False, log=lambda *a: None)
        brain = Brain(lambda data: [robot.frame_in(b, 0)
                                    for b in proto.Parser().feed(data)],
                      log=lambda *a: None)
        sync = lambda: [brain.receive(b, 0.0)
                        for b in proto.Parser().feed(robot.telemetry())]
        brain.drive(300, 300, 10, 0.0)
        brain.tick(0.0)
        robot.command("hold", 0)
        sync()
        brain.tick(0.1)
        self.assertEqual(brain.telemetry.held, 1)
        self.assertIsNone(brain.move)  # после снятия сам не поедет
        self.assertIsNone(robot.source)
        brain.stop()
        sync()
        self.assertEqual(brain.telemetry.held, 0)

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
