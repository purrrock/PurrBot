"""Программа "мозга": пульс H, команды M, приём телеметрии.

На ПК:       python brain.py --port socket://127.0.0.1:5555   (эмулятор)
             python brain.py --port COM5                      (Blue Pill, PA9/PA10)
С телефона:   python brain.py --web 8080
На Orange Pi: python brain.py --port /dev/ttyS<N>
"""
import argparse
import math
import random
import signal
import sys
import threading
import time
from pathlib import Path

import serial

import console
import service
from cat_ai import Obs
from explore import Explore
from find_cat import FindCat
from journal import Journal
from play import Play

STATES = {"sleep": "жду, пока кот шевельнётся", "look": "ищу: смотрю",
          "turn": "поворот", "drive": "ищу: переезжаю", "check": "кажется, вижу",
          "aim": "поворачиваюсь к коту", "found": "нашёл", "search": "высматриваю",
          "tease": "дразню", "twitch": "дёргаюсь", "dash": "удираю",
          "escape": "обхожу препятствие", "caught": "поймали!",
          "hide": "прячусь", "lurk": "сижу в засаде", "gaze": "смотрю на кота",
          "back": "отъезжаю", "wait": "жду", "unstick": "выбираюсь"}
import proto
import web

HEARTBEAT_S = 0.2
MOTORS_S = 0.05   # повтор M
TAIL_S = 0.1      # повтор W
LINK_LOST_S = 0.5
MAX_DURATION_S = 10.0
WATCHDOG_S = 1.0    # как часто сообщать systemd, что цикл жив
CAMERA_RETRY_S = 10.0
EXIT_OFF = 3        # см. RestartPreventExitStatus в purrbot.service
# Один и тот же кадр дольше этого не кормим в поиск: иначе шум копится до
# find_cat.SURE_S. Редкие кадры (раз в 1–3 с) стыкует find_cat.HOLD_S.
CAT_FRESH_S = 0.5
GOAL_RESEND_S = 0.5  # повторяем цель, пока STM32 не покажет её номер

MOVES = {"w": (1, 1), "s": (-1, -1), "a": (-1, 1), "d": (1, -1)}
HELP = """w s a d [сек]        - ехать (по умолчанию 1 с)
m ЛЕВ ПРАВ [сек]     - скорости колёс -1000..1000
x или Enter          - стоп
turn ГРАДУСЫ         - поворот: + против часовой, - по часовой
tof                  - расстояния ToF, мм
go СМ [СМ/С]         - проехать; go 9999 - до препятствия; назад (минус) до 100 см
v ЧИСЛО              - скорость для w s a d
find                 - найти кота (нужен --camera)
explore              - исследователь (нужен --camera)
play                 - игра с котом (нужен --camera)
p [1-4]              - писк
t [0-2] [сек]        - хвост: стоп, виляние, рывки
hang СЕК             - "зависнуть": пульс пропадает
off                  - H,0 (выключаюсь) и выход
q                    - выход без H,0"""


class Brain:
    """Без ввода-вывода: время передаётся снаружи, кадры уходят в send()."""

    def __init__(self, send, log=print):
        self.send_bytes = send
        self.log = log
        self.seq = 0
        self.speed = 400
        self.move = None  # (left, right, до какого времени)
        self.bad_version = None  # о какой версии прошивки уже сказали
        self.goal = random.randrange(256)  # номер последней цели
        self.pending = None  # (поля кадра, до какого времени повторять)
        self.rotation = None  # (номер поворота режима, номер цели)
        self.tail = None  # (режим, до какого времени)
        self.next_beat = self.next_motors = self.next_tail = 0.0
        self.telemetry = None
        self.hit = 0  # сторона последнего удара, пока идёт реакция STM32
        self.last_rx = None
        self.linked = False
        self.finder = None  # режим "Найди кота"
        self.cat = None     # (время кадра, (угол, расстояние))
        self.camera = None
        self.find_state = ""  # для страницы

    def find(self, now):
        if not self.camera or not self.linked:
            self.find_state = "нужны камера и связь с STM32"
            self.log(self.find_state)
            return
        self.camera.explore = False
        self.finder, self.cat = FindCat(), None
        self.find_state = "ищу кота"
        self.log(self.find_state)

    def play(self, now):
        self.find(now)
        if self.finder:
            self.finder = Play()
            self.find_state = "игра"
            self.log(self.find_state)

    def explore(self, now):
        self.find(now)
        if not self.finder:
            return
        try:
            import oiv7
            if not oiv7.MODEL.exists():
                raise OSError(f"нет файла {oiv7.MODEL.name}")
        except (ImportError, OSError) as e:
            self.finder, self.find_state = None, str(e)
            self.log(self.find_state)
            return
        self.finder, self.find_state = Explore(), "исследую"
        self.journal = Journal(Path(__file__).with_name("explorer_log"))
        self.frame_time = 0.0
        self.camera.explore = True

    def _record(self, now):
        shot = self.camera.objects
        if not shot or shot[0] == self.frame_time or not self.finder.looking(shot[0]):
            return
        self.frame_time, boxes, frame = shot
        # Координат у настоящего робота пока нет, поэтому место одно.
        for item, box in self.journal.add("дом", boxes):
            self.camera.crop(frame, box, self.journal.folder / f"{item['id']}.jpg")

    def wheels(self):
        """Для анимации на странице: заданные, а не измеренные скорости."""
        source = self.telemetry.source if self.telemetry else "-"
        if source == "O" and self.move:
            return self.move[:2]
        return {"R": (600, 600), "B": (-600, -600)}.get(source, (0, 0))

    def sound(self, number=1):
        if 1 <= number <= 4:
            self.send("B", number)

    def wag(self, mode, duration, now):
        if not self.tail:
            self.next_tail = now  # первый кадр сразу
        duration = max(0.0, min(MAX_DURATION_S, duration))
        self.tail = (max(0, min(2, mode)), now + duration)

    def _still(self, now):
        if self.tail:
            self.tail = (proto.TAIL_STILL, now)

    def send_goal(self, kind, now, *values):
        """R или D. Возвращает номер цели."""
        self.goal = (self.goal + 1) % 256
        self.pending = ((kind, self.goal, *values), now + GOAL_RESEND_S)
        self.next_motors = now
        return self.goal

    def _rotate(self, rotate, now):
        """Поворот режима поиска отдаём STM32, если прошивка это умеет."""
        t = self.telemetry
        if rotate and t.goal_id is not None and t.yaw is not None:
            if not self.rotation or self.rotation[0] != rotate[0]:
                self.rotation = (rotate[0], self.send_goal("R", now, rotate[1]))
        elif self.rotation:
            # Режим передумал раньше, чем STM32 довернул.
            if self.pending or t.goal_status == proto.GOAL_RUNNING:
                self.send_goal("R", now, 0)
            self.rotation = None

    def cancel_find(self):
        self.rotation = None
        if self.camera:
            self.camera.explore = False
        if self.finder:
            self.finder, self.find_state = None, "режим выключен"
            self._still(0.0)

    def _find(self, now):
        t = self.telemetry
        if not t or t.source == "R":
            self.cancel_find()  # пульт отменяет поиск
            self.move = None
            return
        if t.posture:  # в руках: режим ждёт, пока поставят
            self.move = None
            self._still(now)
            return
        fresh = self.cat and now - self.cat[0] < CAT_FRESH_S
        turned = bool(self.rotation and t.goal_id == self.rotation[1]
                      and t.goal_status != proto.GOAL_RUNNING)
        act = self.finder.update(now, Obs(turned=turned, cat=self.cat[1] if fresh else None,
                                          bumper=t.bumpers or (self.hit or 3 if t.source == "B" else 0),
                                          pir=t.pir or 0, ir=t.ir, stall=t.stall,
                                          yaw=None if t.yaw is None
                                          else math.radians(t.yaw / 100)))
        self.move = (act.left, act.right, now + 0.2)
        self._rotate(act.rotate, now)
        if act.tail:
            self.wag(act.tail, 0.2, now)
        else:
            self._still(now)
        if act.squeak:
            self.sound(1)
        if isinstance(self.finder, Play):
            self.find_state = "игра: " + STATES.get(act.state, act.state)
            return
        if isinstance(self.finder, Explore):
            if act.state != "failed":
                self._record(now)
                self.find_state = f"исследую, находок: {len(self.journal.items)}"
            else:
                self.log(f"обход закончен, находок: {len(self.journal.items)}")
                self.cancel_find()
                self.move = (0, 0, now)
            return
        if act.state in ("found", "failed"):
            self.find_state = "кот найден" if act.state == "found" else "кота не нашёл"
            self.log(self.find_state)
            if act.state == "found":
                self.camera.save("found.jpg")
                self.sound(4)
            self.finder = None
            self.move = (0, 0, now)
            self._still(now)

    def send(self, *fields):
        self.send_bytes(proto.frame(",".join(map(str, (self.seq, *fields)))))
        self.seq = (self.seq + 1) % 256

    def drive(self, left, right, duration, now):
        clamp = lambda v: max(-1000, min(1000, v))
        duration = max(0.0, min(MAX_DURATION_S, duration))
        self.cancel_find()
        self.pending = None
        self.move = (clamp(left), clamp(right), now + duration)
        self.next_motors = now

    def stop(self):
        self.cancel_find()
        self.move = self.tail = self.pending = None
        self.send("S")
        self.send("W", proto.TAIL_STILL)

    def receive(self, body, now):
        version = proto.version(body)
        if version not in (None, proto.VERSION) and version != self.bad_version:
            self.bad_version = version
            self.log(f"версия протокола STM32 {version}, а программы "
                     f"{proto.VERSION}: обновите "
                     + ("программу" if version > proto.VERSION else "прошивку"))
        t = proto.parse_telemetry(body)
        if t is None:
            return
        self.last_rx = now
        if not self.linked:
            self.linked = True
            self.log("связь с STM32 есть")
            if t.version is None:
                self.log("прошивка без номера версии протокола: обновите её")
        old = self.telemetry
        key = lambda x: (x.bumpers, x.fault, x.source, x.off_req, x.pir, x.ir,
                         x.posture, x.held, x.stall, x.goal_id, x.goal_status)
        if old is None or key(old) != key(t):
            self.log(f"бампер={t.bumpers} авария={t.fault} "
                     f"управляет={t.source} off_req={t.off_req} pir={t.pir} ик={t.ir} "
                     f"положение={t.posture} стоп_из_терминала={t.held} заклинило={t.stall}")
        if old and t.goal_id is not None and t.goal_status > proto.GOAL_RUNNING \
                and (old.goal_id, old.goal_status) != (t.goal_id, t.goal_status):
            self.log(f"цель {t.goal_id}: статус={t.goal_status} сделано={t.goal_done}")
        self.telemetry = t
        # Отъехав, STM32 бампер уже не держит, а source ещё "B".
        if t.bumpers:
            self.hit = t.bumpers
        elif t.source != "B":
            self.hit = 0

    def tick(self, now):
        """Вызывается из главного цикла: завис цикл - пропал и пульс."""
        if self.linked and now - self.last_rx > LINK_LOST_S:
            self.linked = False
            self.cancel_find()
            self.move = self.tail = self.pending = None  # сами потом не поедем
            self.telemetry = None
            self.log("нет телеметрии от STM32")
        if now >= self.next_beat:
            self.next_beat = now + HEARTBEAT_S
            self.send("H", 1)
        if self.finder:
            self._find(now)
        if self.telemetry and self.telemetry.posture:
            self.move = None  # поставят - сами не поедем
        if self.telemetry and self.telemetry.held:
            self.cancel_find()  # снимут блокировку - сами не поедем
            self.move = None
        if self.pending:
            fields, until = self.pending
            t = self.telemetry
            if (t and t.goal_id == fields[1]) or now >= until:
                self.pending = None
            elif now >= self.next_motors:
                self.next_motors = now + MOTORS_S
                self.send(*fields)
        # Пока поворачивает STM32, M не шлём: ненулевая M отменяет цель.
        if self.move and not self.rotation and now >= self.next_motors:
            left, right, until = self.move
            if now >= until:
                # M,0,0, а не S: S остановил бы и пульт, и реакцию на удар
                self.move = None
                left = right = 0
            self.next_motors = now + MOTORS_S
            self.send("M", left, right)
        if self.tail and now >= self.next_tail:
            mode, until = self.tail
            if now >= until or not mode:
                self.tail, mode = None, proto.TAIL_STILL
            self.next_tail = now + TAIL_S
            self.send("W", mode)

    def command(self, line, now):
        """Возвращает "quit", "off", ("hang", сек) или None."""
        name, *args = line.split() or ["x"]
        try:
            if name in MOVES:
                left, right = (k * self.speed for k in MOVES[name])
                self.drive(left, right, float(args[0]) if args else 1.0, now)
            elif name == "tof":
                mm = self.telemetry.tof if self.telemetry else (None,) * 3
                self.log("ToF Л/Ц/П, мм: "
                         + " ".join("-" if v is None else str(v) for v in mm))
            elif name in ("turn", "go"):
                values = [int(a) for a in args]
                self.cancel_find()
                self.move = None
                if name == "turn":
                    self.send_goal("R", now, max(-3600, min(3600, values[0])))
                else:
                    speed = values[1] if len(values) > 1 else 0
                    self.send_goal("D", now, max(-9999, min(9999, values[0])),
                                   max(0, min(99, speed)))
            elif name == "m":
                duration = float(args[2]) if len(args) > 2 else 1.0
                self.drive(int(args[0]), int(args[1]), duration, now)
            elif name == "p":
                self.sound(int(args[0]) if args else 1)
            elif name == "t":
                mode = int(args[0]) if args else proto.TAIL_WAG
                self.wag(mode, float(args[1]) if len(args) > 1 else 3.0, now)
            elif name == "play":
                self.play(now)
            elif name == "explore":
                self.explore(now)
            elif name == "find":
                self.find(now)
            elif name == "x":
                self.stop()
            elif name == "v":
                self.speed = max(0, min(1000, int(args[0])))
            elif name == "hang":
                return "hang", float(args[0])
            elif name in ("q", "off"):
                return "quit" if name == "q" else "off"
            else:
                self.log(HELP)
        except (ValueError, IndexError):
            self.log(HELP)
        return None


def open_camera(brain, source):
    """В своём потоке: загрузка OpenCV и модели не должна задерживать пульс."""
    while True:
        try:
            import vision  # OpenCV нужен только с камерой
            brain.camera = vision.Camera(source)
            brain.log("камера готова")
            return
        except ImportError as e:
            brain.log(f"камера недоступна: {e}")
            return
        except (Exception, SystemExit) as e:  # нет модели, камера не открылась
            brain.log(f"камера: {e}")
        time.sleep(CAMERA_RETRY_S)


def interrupt(signum, frame):
    """systemctl stop: выйти так же, как по Ctrl+C, остановив моторы."""
    signal.signal(signal.SIGTERM, signal.SIG_IGN)
    raise KeyboardInterrupt


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--port", default="socket://127.0.0.1:5555")
    ap.add_argument("--web", type=int, metavar="ПОРТ",
                    help="страница управления для телефона")
    ap.add_argument("--camera", metavar="N",
                    help="номер камеры или видеофайл для режима find")
    ap.add_argument("--poweroff", action="store_true",
                    help="по просьбе STM32 выключить компьютер (для службы)")
    args = ap.parse_args()

    signal.signal(signal.SIGTERM, interrupt)
    port = serial.serial_for_url(args.port, baudrate=115200, timeout=0.005,
                                 write_timeout=0.5)
    brain = Brain(port.write)
    parser = proto.Parser()
    if args.camera is not None:
        threading.Thread(target=open_camera, args=(brain, args.camera),
                         daemon=True).start()
    lines = console.start()
    print(HELP)
    server = None
    if args.web:
        server = web.Server("0.0.0.0", args.web)
        print(f"страница: http://{web.lan_address()}:{args.web}")

    off = False
    ready = False
    next_watchdog = 0.0
    try:
        while not off:
            data = port.read(256)
            now = time.monotonic()
            for body in parser.feed(data):
                brain.receive(body, now)
            if brain.telemetry and brain.telemetry.off_req:
                print("STM32 просит выключиться")
                off = True
                break
            if brain.camera:
                brain.cat = brain.camera.latest
            while not lines.empty():
                result = brain.command(lines.get(), now)
                if result == "quit":
                    return
                if result == "off":
                    off = True
                elif result:  # hang
                    print("зависли...")
                    time.sleep(result[1])
                    brain.cancel_find()
                    brain.move = brain.tail = None
                    port.reset_input_buffer()
                    brain.last_rx = time.monotonic()
                    print("отвисли")
            if not off:
                if server:
                    server.poll(brain, time.monotonic())
                brain.tick(time.monotonic())
                if not ready:
                    ready = True
                    service.notify("READY=1")
                if time.monotonic() >= next_watchdog:
                    next_watchdog = time.monotonic() + WATCHDOG_S
                    service.notify("WATCHDOG=1")
    except KeyboardInterrupt:
        # выключают саму плату (не перезагрузка и не перезапуск службы)
        if args.poweroff and service.powering_off():
            off = True
    except serial.SerialException as e:
        raise SystemExit(f"порт потерян: {e}")  # systemd перезапустит
    finally:
        try:
            brain.send("M", 0, 0)
            brain.send("W", proto.TAIL_STILL)
            if off:
                brain.send("H", 0)
            port.flush()
            port.close()
        except (serial.SerialException, OSError):
            pass
    if off:
        if args.poweroff:
            service.poweroff()
        sys.exit(EXIT_OFF)


if __name__ == "__main__":
    main()
