"""Эмулятор Blue Pill: TCP вместо UART. Повторяет brain.c, link.c и safety.c
в части, видимой для Orange Pi. При изменении прошивки править и его.
"""
import argparse
import select
import socket
import time

import console
import proto

HELP = """bl br bb  - удар бампером (левый, правый, оба)
r         - нажать / отпустить кнопку пульта "вперёд"
il ic ir  - препятствие перед ИК-датчиком: есть / нет
pir       - движение у датчика PIR: есть / нет
up flip   - подняли, перевернули: да / нет
f         - авария драйвера (nFAULT)
hold      - пробел в терминале: стоп и блокировка мозга / снять
low       - разряд батареи (off_req)
st        - заклинило колесо
i         - состояние
reset     - перезагрузить STM32"""


def signs(wheels):
    return tuple((v > 0) - (v < 0) for v in wheels)


class BrainGuard:
    """Порт App/Src/brain.c, время в миллисекундах."""

    def __init__(self, now):
        self.restarts = 0
        self.last_seq = -1
        self.last_beat = 0
        self._enter("boot", now)

    def _enter(self, state, now):
        self.state, self.since = state, now

    def _restart(self, now):
        if self.restarts >= 3:
            self._enter("failed", now)
        else:
            self.restarts += 1
            self._enter("restart", now)

    def heartbeat(self, seq, alive, now):
        if self.state not in ("boot", "ok", "silent") or seq == self.last_seq:
            return
        self.last_seq, self.last_beat = seq, now
        if not alive:
            self._enter("shutdown", now)
        elif self.state != "ok":
            self._enter("ok", now)

    def update(self, now):
        in_state, quiet = now - self.since, now - self.last_beat
        if self.state == "boot" and in_state >= 120_000:
            self._restart(now)
        elif self.state == "ok":
            if quiet >= 2_000:
                self._enter("silent", now)
            elif in_state >= 600_000:
                self.restarts = 0
        elif self.state == "silent" and quiet >= 30_000:
            self._restart(now)
        elif self.state == "restart" and in_state >= 5_000:
            self.last_seq = -1
            self._enter("boot", now)
        elif self.state == "shutdown" and in_state >= 20_000:
            self._enter("off", now)

    @property
    def powered(self):
        return self.state not in ("restart", "failed", "off")


class Robot:
    def __init__(self, now=0, guard=True, log=print):
        self.log = log
        self.guard = BrainGuard(now) if guard else None
        self.source = None  # None, "O", "R", "B"
        self.wheels = (0, 0)
        self.last_command = 0
        self.bump = None  # (начало, бампер)
        self.tail = proto.TAIL_STILL
        self.tail_command = 0
        self.fault = self.off_req = self.pir = self.ir = 0
        self.vbat = 7400
        self.enc = [0, 0]
        self.seq = 0
        self.posture = 0  # как imu_posture_t
        self.held = 0     # пробел в терминале
        self.stall = 0
        self.stall_block = None  # (знаки команды, время)
        self.yaw = 0      # сотые градуса; None - нет IMU
        self.shown = "boot"
        self.goal = None  # выполняемая цель: dict
        self.tof = [2000, 2000, 2000]  # мм; None - нет датчика
        self.goal_id = self.goal_status = self.goal_done = 0

    def _drive(self, source, wheels, now):
        if self.posture or (self.held and source == "O"):
            return
        if self.ir and sum(wheels) > 0:
            self.stop("препятствие")
            return
        if (self.source, self.wheels) != (source, wheels):
            self.log(f"моторы L={wheels[0]} R={wheels[1]} ({source})")
        self.source, self.wheels, self.last_command = source, wheels, now
        self.fault = 0

    def stalled(self, now):
        """Заклинивание: стоп, а при езде мозга ещё и пауза, как в safety.c."""
        if not self.source:
            return
        if self.source == "O":
            self.stall_block = (signs(self.wheels), now)
            self.stall = 1
        self.stop("заклинило")

    def _goal(self, kind, values, now):
        """Упрощённый goal.c: 90 град/с и заданная скорость, без выбега."""
        new_id, value = values[0], values[1]
        if self.goal_status != proto.GOAL_NONE and new_id == self.goal_id:
            return
        self._cancel_goal()
        self.goal_id, self.goal_done = new_id, 0
        if not value:
            self.goal_status = proto.GOAL_DONE
            return
        if kind == "R" and self.yaw is None:
            self.goal_status = proto.GOAL_NO_SENSOR
            return
        if kind == "D" and value < -proto.GOAL_BACK_MAX_CM:
            self.goal_status = proto.GOAL_REJECTED
            return
        sign = 1 if value > 0 else -1
        wheels = (-400 * sign, 400 * sign) if kind == "R" else (400 * sign, 400 * sign)
        speed = 90 if kind == "R" else (values[2] or 15)
        self.goal_status = proto.GOAL_RUNNING
        self.goal = {"kind": kind, "value": value, "speed": speed,
                     "wheels": wheels, "t": now, "done": 0.0, "yaw": self.yaw}
        self._goal_update(now)

    def _cancel_goal(self):
        if self.goal:
            self.goal, self.goal_status = None, proto.GOAL_CANCELLED
            if self.source == "O":
                self.stop("цель отменена")

    def _goal_end(self, status):
        self.goal, self.goal_status = None, status
        if self.source == "O":
            self.stop("цель")

    def _goal_update(self, now):
        g = self.goal
        if not g:
            return
        if self.source not in (None, "O") or self.posture or self.held:
            return self._goal_end(proto.GOAL_BLOCKED if self.bump
                                  else proto.GOAL_CANCELLED)
        if self.bump:
            return self._goal_end(proto.GOAL_BLOCKED)
        if self.stall:
            return self._goal_end(proto.GOAL_STALL)
        if self.ir and sum(g["wheels"]) > 0:
            return self._goal_end(proto.GOAL_BLOCKED)
        sign = 1 if g["value"] > 0 else -1
        g["done"] = min(abs(g["value"]),
                        g["done"] + g["speed"] * (now - g["t"]) / 1000)
        g["t"] = now
        self.goal_done = sign * int(g["done"])
        if g["kind"] == "R":
            yaw = g["yaw"] + sign * g["done"] * 100
            self.yaw = round((yaw + 17999) % 36000 - 17999)
        if g["done"] >= abs(g["value"]):
            return self._goal_end(proto.GOAL_DONE)
        self._drive("O", g["wheels"], now)

    def _wag(self, mode):
        if mode != self.tail:
            self.log(f"хвост {mode}")
        self.tail = mode

    def stop(self, reason):
        if self.source or self.bump:
            self.log(f"стоп: {reason}")
        self.source, self.wheels, self.bump = None, (0, 0), None

    def frame_in(self, body, now):
        f = body.split(",")
        try:
            seq, kind, values = int(f[0]), f[1], [int(x) for x in f[2:]]
        except (ValueError, IndexError):
            return
        if not 0 <= seq <= 255:
            return
        if kind == "H" and values in ([0], [1]):
            if self.guard:
                self.guard.heartbeat(seq, values[0], now)
        elif kind == "B" and len(values) == 1 and 1 <= values[0] <= 4:
            self.log(f"звук {values[0]}")
        elif kind == "W" and len(values) == 1 and 0 <= values[0] <= 2:
            if not self.guard or self.guard.state == "ok":
                self.tail_command = now
                self._wag(values[0])
        elif kind == "S" and not values:
            self.held = 0
            self._cancel_goal()
            self.stop("S от мозга")
        elif ((kind == "R" and len(values) == 2 and -3600 <= values[1] <= 3600)
              or (kind == "D" and len(values) == 3 and -9999 <= values[1] <= 9999
                  and 0 <= values[2] <= 99)) and 0 <= values[0] <= 255:
            if not self.guard or self.guard.state == "ok":
                self._goal(kind, values, now)
        elif (kind == "M" and len(values) == 2
              and all(-1000 <= v <= 1000 for v in values)):
            if self.guard and self.guard.state != "ok":
                return
            if values == [0, 0]:
                if self.source == "O" and not self.goal:
                    self.stop("M,0,0")
            elif not self.bump and self.source in (None, "O"):
                if self.stall and signs(values) == self.stall_block[0]:
                    return
                self.stall = 0
                self._cancel_goal()
                self._drive("O", tuple(values), now)

    def command(self, name, now):
        if name in ("up", "flip"):
            posture = 1 if name == "up" else 3
            self.posture = 0 if self.posture == posture else posture
            if self.posture:
                self.stop("подняли" if posture == 1 else "перевернули")
            self.log(f"положение={self.posture}")
        elif name in ("bl", "br", "bb"):
            if self.posture:
                return
            self.stop("бампер")
            self.bump = (now, {"bl": 1, "br": 2, "bb": 3}[name])
        elif name == "r":
            if self.source == "R":
                self.stop("кнопку отпустили")
            elif not self.bump:
                self._drive("R", (600, 600), now)
        elif name in ("il", "ic", "ir"):
            self.ir ^= {"il": 1, "ic": 2, "ir": 4}[name]
            self.log(f"ИК={self.ir}")
        elif name == "pir":
            self.pir ^= 1
            self.log(f"PIR={self.pir}")
        elif name == "f":
            if self.source:
                self.fault = 1
                self.stop("авария драйвера")
        elif name == "hold":
            self.held ^= 1
            if self.held:
                self.stop("пробел")
            self.log(f"блокировка мозга={self.held}")
        elif name == "low":
            self.off_req = 1
            self.vbat = 6200
        elif name == "st":
            self.stalled(now)
        elif name == "i":
            state = self.guard.state if self.guard else "выкл."
            self.log(f"мозг: {state}, моторы {self.wheels}, хвост {self.tail}")
        else:
            self.log(HELP)

    def update(self, now):
        if self.stall and now - self.stall_block[1] >= 5000:
            self.stall = 0
        if self.source and self.ir and sum(self.wheels) > 0:
            self.stop("препятствие")
        if self.bump:
            age = now - self.bump[0]
            turn = (-600, 600) if self.bump[1] == 2 else (600, -600)
            if age >= 1100:
                self.stop("реакция на удар окончена")
            elif age >= 700:
                self._drive("B", turn, now)
            elif age >= 200:
                self._drive("B", (-600, -600), now)
        self._goal_update(now)
        if self.source == "O" and now - self.last_command >= 500:
            self.stop("нет M 500 мс")
        if self.source == "R" and now - self.last_command >= 5000:
            self.stop("предел пульта")
        if any(self.wheels):
            self.enc[0] += abs(self.wheels[0]) // 200
            self.enc[1] += abs(self.wheels[1]) // 200
        if self.tail and now - self.tail_command >= 500:
            self._wag(proto.TAIL_STILL)
        if self.guard:
            self.guard.update(now)
            if self.guard.state != self.shown:
                self.shown = self.guard.state
                self.log(f"мозг: {self.shown}")
                if self.shown != "ok" and self.source == "O":
                    self.stop("мозг молчит")
                if self.shown != "ok":
                    self._wag(proto.TAIL_STILL)

    @property
    def powered(self):
        return not self.guard or self.guard.powered

    def telemetry(self):
        bumpers = self.bump[1] if self.bump and not self.source else 0
        source = "B" if self.bump else self.source or "-"
        body = (f"{self.seq},T,{bumpers},{self.fault},{self.vbat},"
                f"{self.enc[0]},{self.enc[1]},"
                f"{source},{self.off_req},{self.pir},{self.ir},"
                f"{self.posture},{'-' if self.yaw is None else self.yaw},{self.held},{self.stall},"
                f"{self.goal_id},{self.goal_status},{self.goal_done},"
                f"{proto.VERSION},"
                + ",".join("-" if mm is None else
                           str(100 if self.ir & (1 << i) else mm)
                           for i, mm in enumerate(self.tof)))
        self.seq = (self.seq + 1) % 256
        return proto.frame(body)


def main():
    ap = argparse.ArgumentParser(description="Эмулятор Blue Pill")
    ap.add_argument("--port", type=int, default=5555)
    ap.add_argument("--no-guard", action="store_true",
                    help="как прошивка без PURRBOT_BRAIN_GUARD")
    args = ap.parse_args()
    millis = lambda: int(time.monotonic() * 1000)

    server = socket.create_server(("127.0.0.1", args.port))
    server.setblocking(False)
    lines = console.start()
    robot = Robot(millis(), not args.no_guard)
    client, parser, next_t = None, proto.Parser(), 0
    print(f"жду brain.py на 127.0.0.1:{args.port}\n{HELP}")

    try:
        while True:
            watch = [server] + ([client] if client else [])
            ready = select.select(watch, [], [], 0.01)[0]
            now = millis()
            try:
                if server in ready:
                    if client:
                        client.close()
                    client, parser = server.accept()[0], proto.Parser()
                    print("мозг подключился")
                elif client in ready:
                    data = client.recv(1024)
                    if not data:
                        raise ConnectionError
                    if robot.powered:  # без питания UART отключён
                        for body in parser.feed(data):
                            robot.frame_in(body, now)
                while not lines.empty():
                    name = lines.get()
                    if name == "reset":
                        robot = Robot(now, not args.no_guard)
                    else:
                        robot.command(name, now)
                robot.update(now)
                if client and robot.powered and now >= next_t:
                    next_t = now + 50
                    client.sendall(robot.telemetry())
            except OSError:
                client.close()
                client = None
                print("мозг отключился")
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
