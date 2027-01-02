"""Симулятор: комната, робот и кот. Нужен только стандартный Python.

python sim.py                  окно; мышью можно двигать кота
python sim.py --web 8001       страница в браузере (tkinter не нужен)
python sim.py --headless 1800  прогон без окна, статистика
  --check                      код 1, если статистика вышла за пороги LIMITS (для CI)
--scenario mouse|ambush|curious|mix  какой сценарий играть
"""
import argparse
import collections
import math
import random

from cat_ai import SCENARIOS, CatAI, Obs
from explore import Explore
from find_cat import FindCat
from journal import Journal
from mapper import PULSE, TOF_ANGLES, TOF_MAX, Mapper
from play import Play
from stm32_emu import Robot

W, H = 4.0, 3.0                      # комната, м
FURNITURE = [(1.0, 0.7, 1.7, 1.2), (2.7, 1.8, 3.4, 2.2)]  # x1, y1, x2, y2
R = 0.1                              # радиус робота
Room = collections.namedtuple("Room", "name w h solids")
HOME = Room("home", W, H, FURNITURE)
# Квартира для "Исследователя": две комнаты и коридор 0,8 м. Всё вне пола - стены.
# У дивана и шкафа щели 15 см до стен: робот (20 см) туда не пролезет.
FLAT = Room("flat", 6.0, 3.5, [
    (3.0, 0.0, 4.0, 1.2), (3.0, 2.0, 4.0, 3.5),      # вокруг коридора
    (4.0, 0.0, 6.0, 0.4), (4.0, 2.8, 6.0, 3.5),      # вокруг малой комнаты
    (0.15, 2.4, 1.3, 3.35),                          # диван в углу
    (1.4, 0.8, 2.0, 1.3),                            # стол
    (5.0, 2.0, 5.85, 2.65),                          # шкаф в углу
])
VMAX, BASE = 0.5, 0.15               # м/с при 1000; колея, м
FOV, RANGE = math.radians(160), 2.5  # камера
DT = 0.05
# Пороги --check на 1800 с сценария mouse. Нарочно широкие: ловят поломку
# (кот не просыпается, робот не убегает, бьётся о стены), а не настройку.
LIMITS = {"с: sleep": (600, 1650), "с: dash": (5, 600), "с: caught": (30, 600),
          "прыжки кота": (5, 100), "писки": (10, 200), "удары": (0, 20)}


def wrap(a):
    return math.atan2(math.sin(a), math.cos(a))


def blocked(x, y, r, room=HOME):
    if not (r <= x <= room.w - r and r <= y <= room.h - r):
        return True
    return any(math.hypot(x - max(a, min(x, c)), y - max(b, min(y, d))) <= r
               for a, b, c, d in room.solids)


def visible(x1, y1, x2, y2, room=HOME):
    n = int(math.hypot(x2 - x1, y2 - y1) / 0.05) + 1
    return not any(blocked(x1 + (x2 - x1) * i / n, y1 + (y2 - y1) * i / n, 0, room)
                   for i in range(n + 1))


class Cat:
    def __init__(self, rng):
        self.rng = rng
        self.x, self.y, self.heading = 3.7, 2.0, math.pi  # за мебелью от робота
        self.mood, self.until, self.interest = "sleep", 20.0, 0.0
        self.held = False

    def update(self, t, robot, robot_moving, wagging=False):
        if self.held:
            self.mood = "idle"
            return
        dist = math.hypot(robot[0] - self.x, robot[1] - self.y)
        sees = dist < 2.0 and visible(self.x, self.y, robot[0], robot[1])
        if self.mood != "sleep":
            # Выдуманные числа: движение манит сильнее, чем один хвост.
            gain = 0.6 if robot_moving else 0.3 if wagging else -0.02
            self.interest += DT * (gain if sees else -0.02)
            self.interest = max(0.0, min(1.0, self.interest))
        if t >= self.until:
            if self.interest > 0.5 and sees:
                self.mood = "stalk" if dist > 0.7 else "pounce"
                self.until = t + (1.0 if self.mood == "stalk" else 0.6)
            else:
                self.mood = self.rng.choices(("idle", "walk", "sleep"), (5, 4, 1))[0]
                self.until = t + self.rng.uniform(2, 40 if self.mood == "sleep" else 8)
                self.heading = self.rng.uniform(-math.pi, math.pi)
        speed = {"walk": 0.25, "stalk": 0.2, "pounce": 1.0}.get(self.mood, 0)
        if self.mood in ("stalk", "pounce"):
            self.heading = math.atan2(robot[1] - self.y, robot[0] - self.x)
        if speed and dist > 0.25:
            x = self.x + speed * DT * math.cos(self.heading)
            y = self.y + speed * DT * math.sin(self.heading)
            if blocked(x, y, 0.15):
                self.heading += math.pi / 2
            else:
                self.x, self.y = x, y


class World:
    def __init__(self, seed=None, find=False, play=False, scenario="mouse",
                 explore=False, items=None, map_file=None):
        rng = random.Random(seed)
        self.t = 0.0
        self.x, self.y, self.a = 2.0, 2.0, 0.0
        self.cat = Cat(rng)
        ai_rng = random.Random(rng.random())
        self.explore = explore
        self.room = FLAT if explore else HOME
        if explore:
            self.cat.x, self.cat.y = 5.5, 1.0
        self.items = [] if items is None else items  # [x, y, название]
        self.journal = Journal(None)
        self.next_frame = 0.0
        # Шум датчиков - свой генератор, чтобы не менять поведение кота.
        self.noise = random.Random(seed)
        self.mapper = Mapper(2.0, 2.0, 0.0)
        if explore and map_file:
            self.mapper.load(map_file)
            # робот стоит там, где его выключили
            self.x, self.y, self.a = self.mapper.extra.get("robot", (self.x, self.y, self.a))
        self.slip = [self.noise.uniform(0.97, 1.03) for _ in range(2)]
        self.ticks, self.drift, self.next_tof = [0.0, 0.0], 0.0, 0.0
        self.ai = (Explore(rng=ai_rng) if explore else Play(rng=ai_rng) if play else FindCat(rng=ai_rng) if find
                   else CatAI(rng=ai_rng, scenario=scenario))
        if explore:
            self.ai.mapper = self.mapper
        self.stm = Robot(guard=False, log=lambda s: None)
        self.seq = 0
        self.quiet = False
        self.action = None
        self.pushing = 0.0  # сколько секунд колёса упираются
        self.shown = "sleep"
        self.stats = collections.Counter()

    def blocked(self, x, y, r):
        return blocked(x, y, r, self.room)

    def visible(self, x1, y1, x2, y2):
        return visible(x1, y1, x2, y2, self.room)

    def look(self):
        """Кадр "камеры": видимые предметы в секторе до 1,5 м, по клеткам 1x1 м."""
        zones, found = {}, []
        for x, y, name in [*self.items, [self.cat.x, self.cat.y, "Cat"]]:
            bearing = wrap(math.atan2(y - self.y, x - self.x) - self.a)
            if (abs(bearing) < FOV / 2 and math.hypot(x - self.x, y - self.y) < 1.5
                    and self.visible(self.x, self.y, x, y)):
                zone = "ABCDEF"[min(5, int(x))] + str(min(4, int(y) + 1))
                found.append((name, bearing + self.noise.gauss(0, 0.03),
                                math.hypot(x - self.x, y - self.y) * self.noise.gauss(1, 0.15)))
                zones.setdefault(zone, []).append([0, 0, 0, 0, 0.9, 0, name])
        self.mapper.frame(found)
        for zone, boxes in zones.items():
            self.journal.add(zone, boxes)

    def save(self):
        self.mapper.extra["robot"] = [self.x, self.y, self.a]
        self.mapper.save()

    def ray(self, angle):
        """VL53L0X: ближайшее препятствие в конусе или None."""
        for n in range(5, int(TOF_MAX / 0.02)):
            d = n * 0.02
            if any(self.blocked(self.x + d * math.cos(self.a + angle + s),
                           self.y + d * math.sin(self.a + angle + s), 0)
                   for s in (-0.07, 0.0, 0.07)):
                return d + self.noise.gauss(0, 0.01 + 0.02 * d)
        return None

    def sense(self, left, right):
        """Показания для карты: импульсы энкодеров, курс с уходом нуля, ToF."""
        pulses = []
        for i, v in enumerate((left, right)):
            self.ticks[i] += abs(v) * DT * self.slip[i] / PULSE
            whole = int(self.ticks[i])
            self.ticks[i] -= whole
            pulses.append(math.copysign(whole, v))
        self.drift += math.radians(0.5) / 60 * DT  # 0,5 градуса в минуту
        self.mapper.move(*pulses, self.a + self.drift + self.noise.gauss(0, 0.005))
        if self.t >= self.next_tof:
            self.next_tof = self.t + 0.1
            self.mapper.tof([self.ray(a) for a in TOF_ANGLES], self.t)

    def find(self):
        """Команда "Найди кота": новый поиск, кот и робот остаются на местах."""
        self.ai = FindCat(rng=random.Random(self.cat.rng.random()))

    def observe(self):
        dx, dy = self.cat.x - self.x, self.cat.y - self.y
        dist, bearing = math.hypot(dx, dy), wrap(math.atan2(dy, dx) - self.a)
        seen = (abs(bearing) < FOV / 2 and dist < RANGE
                and self.visible(self.x, self.y, self.cat.x, self.cat.y))
        pir = (self.cat.mood in ("walk", "stalk", "pounce") and dist < 3
               and abs(wrap(bearing - math.pi)) < math.radians(50)
               and self.visible(self.x, self.y, self.cat.x, self.cat.y))
        bumper = self.stm.bump[1] if self.stm.bump else 0
        return Obs((bearing, dist) if seen else None, bumper, int(pir), self.quiet,
                   self.ir(), self.a, self.stm.stall)

    def ir(self):
        """Три луча по 15 см от корпуса: левый, центр, правый."""
        bits = 0
        for bit, side in ((1, 0.6), (2, 0.0), (4, -0.6)):
            a = self.a + side
            if (self.blocked(self.x + 0.25 * math.cos(a), self.y + 0.25 * math.sin(a), 0)
                    or math.hypot(self.x + 0.2 * math.cos(a) - self.cat.x,
                                  self.y + 0.2 * math.sin(a) - self.cat.y) < 0.15):
                bits |= bit
        return bits

    def step(self):
        self.t += DT
        ms = int(self.t * 1000)
        self.action = act = self.ai.update(self.t, self.observe())
        self.stm.frame_in(f"{self.seq},M,{act.left},{act.right}", ms)
        self.seq = (self.seq + 1) % 256
        self.stm.frame_in(f"{self.seq},W,{act.tail}", ms)
        self.seq = (self.seq + 1) % 256
        self.stm.ir = self.ir()
        self.stm.yaw = round(math.degrees(self.a) * 100)
        self.stm.update(ms)
        left, right = (v / 1000 * VMAX for v in self.stm.wheels)
        a = self.a + (right - left) / BASE * DT
        v = (left + right) / 2
        x, y = self.x + v * DT * math.cos(a), self.y + v * DT * math.sin(a)
        self.a = wrap(a)
        if self.explore:
            self.sense(left, right)
        if not self.blocked(x, y, R):
            self.x, self.y = x, y
            self.pushing = 0.0
        elif v <= 0 and (left or right):
            # Сзади бампера нет: упор виден только по энкодерам.
            self.pushing += DT
            if self.pushing >= 0.5:
                self.pushing = 0.0
                self.stm.stalled(ms)
                self.stats["заклинивания"] += 1
        elif not self.stm.bump and v > 0:  # бампер только спереди
            side = "br" if self.blocked(self.x + R * math.cos(a - 0.5),
                                   self.y + R * math.sin(a - 0.5), 0.05) else "bl"
            self.stm.command(side, ms)
            self.mapper.bump(-0.5 if side == "br" else 0.5)
            self.stats["удары"] += 1
        if self.explore and self.ai.looking(self.t) and self.t >= self.next_frame:
            self.next_frame = self.t + 0.4  # как у детектора на плате
            self.look()
        if self.explore and int(self.t / 5) != int((self.t - DT) / 5):
            self.save()
        before = self.cat.mood
        if self.explore:
            self.cat.mood, self.cat.interest = "sleep", 0.0
        else:
            self.cat.update(self.t, (self.x, self.y), bool(left or right),
                        bool(self.stm.tail))
        if self.cat.mood == "pounce" and before != "pounce":
            self.stats["прыжки кота"] += 1
        self.stats["с: " + act.state] += DT
        if act.state != self.shown:
            if self.shown == "lurk" and act.state == "dash":
                self.stats["из засады"] += 1
            self.shown = act.state
        if act.squeak:
            self.stats["писки"] += 1


def tail_angle(mode, t):
    """Отклонение хвоста для рисунка, рад (формы как в App/Src/tail.c)."""
    if mode == 1:
        return 0.6 * math.sin(t * 2 * math.pi / 0.6)
    if mode == 2:
        p = t % 1.2
        return 0.6 if p < 0.15 else -0.6 if p < 0.3 else 0.0
    return 0.0


def check(stats):
    """Показатели вне LIMITS, по строке на каждый."""
    return [f"{name}: {stats[name]:.0f}, ожидалось от {low} до {high}"
            for name, (low, high) in LIMITS.items()
            if not low <= stats[name] <= high]


def gui(world):
    import tkinter as tk
    S = 200  # пикселей на метр
    root = tk.Tk()
    root.title("PurrBot sim: мышь двигает кота, F - найти кота, Q - тихие часы")
    c = tk.Canvas(root, width=W * S, height=H * S, bg="#f4efe6")
    c.pack()
    squeak_until = [0.0]

    def px(x, y):
        return x * S, (H - y) * S

    def circle(x, y, r, **kw):
        cx, cy = px(x, y)
        c.create_oval(cx - r * S, cy - r * S, cx + r * S, cy + r * S, **kw)

    def grab(e):
        world.cat.held = True
        x, y = e.x / S, H - e.y / S
        if not blocked(x, y, 0.15):
            world.cat.x, world.cat.y = x, y

    def release(_):
        world.cat.held = False

    def toggle_quiet(_):
        world.quiet = not world.quiet

    root.bind("f", lambda _: world.find())
    c.bind("<Button-1>", grab)
    c.bind("<B1-Motion>", grab)
    c.bind("<ButtonRelease-1>", release)
    root.bind("q", toggle_quiet)

    def frame():
        world.step()
        act, cat = world.action, world.cat
        if act.squeak:
            squeak_until[0] = world.t + 0.8
        c.delete("all")
        for a, b, x, y in FURNITURE:
            c.create_rectangle(*px(a, y), *px(x, b), fill="#b59f7b")
        cx, cy = px(world.x, world.y)
        r = 0.7 * S
        c.create_arc(cx - r, cy - r, cx + r, cy + r, outline="#aaa",
                     start=math.degrees(world.a - FOV / 2), extent=math.degrees(FOV))
        wag = tail_angle(world.stm.tail, world.t)
        tail = world.a + math.pi + wag
        c.create_line(cx, cy, *px(world.x + 0.22 * math.cos(tail),
                                  world.y + 0.22 * math.sin(tail)), width=3)
        circle(world.x, world.y, R, fill="#6a8")
        c.create_line(cx, cy, *px(world.x + R * math.cos(world.a),
                                  world.y + R * math.sin(world.a)), width=2)
        circle(cat.x, cat.y, 0.15, fill="#e9a23b")
        c.create_text(*px(cat.x, cat.y + 0.22), text=f"{cat.mood} {cat.interest:.0%}")
        if world.t < squeak_until[0]:
            c.create_text(cx, cy - 35, text="Пи-Пи", font=("", 14))
        c.create_text(8, 8, anchor="nw", text=f"робот: {act.state}   t={world.t:.0f} с"
                      + ("   тихие часы" if world.quiet else ""))
        root.after(int(DT * 1000), frame)

    frame()
    root.mainloop()


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--headless", type=float, metavar="СЕК")
    ap.add_argument("--seed", type=int)
    ap.add_argument("--find", action="store_true", help='режим "Найди кота"')
    ap.add_argument("--play", action="store_true", help='режим "Игра"')
    ap.add_argument("--scenario", choices=(*SCENARIOS, "mix"), default="mouse")
    ap.add_argument("--web", type=int, metavar="ПОРТ", help="симулятор в браузере")
    ap.add_argument("--check", action="store_true", help="проверить статистику")
    args = ap.parse_args()
    if args.check and (args.headless != 1800 or args.find or args.play
                       or args.web or args.scenario != "mouse"):
        ap.error("--check: только с --headless 1800 и сценарием mouse")
    mode = ("play" if args.play else "find" if args.find
            else {"mouse": "cat"}.get(args.scenario, args.scenario))
    if args.web:
        import simweb
        return simweb.serve(args.web, mode, args.seed)
    world = World(args.seed, args.find, args.play, args.scenario)
    if not args.headless:
        return gui(world)
    while world.t < args.headless:
        world.step()
        if args.find and world.action.state in ("found", "failed"):
            print(f"{world.action.state} за {world.t:.0f} с")
            break
    for name, value in sorted(world.stats.items()):
        print(f"{name:14} {value:8.0f}")
    if args.check:
        errors = check(world.stats)
        if errors:
            raise SystemExit("\n".join(["симулятор: поведение сломано", *errors]))


if __name__ == "__main__":
    main()
