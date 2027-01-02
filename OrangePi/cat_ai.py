""""Кошачий интеллект": наблюдения на входе, команды колёсам на выходе.

Без ввода-вывода и часов: время (секунды) передаётся снаружи, поэтому один
и тот же код работает в симуляторе (sim.py) и позже на Orange Pi.
Робот - мышь: он никогда не едет в сторону кота.

Сценарии: "mouse" (удирает и дразнит), "ambush" (прячется и виляет хвостом),
"curious" (смотрит на кота, пищит и отъезжает), "mix" - выбирает сам.
"""
import math
import random
from dataclasses import dataclass


@dataclass
class Obs:
    cat: tuple | None = None  # (угол, рад, + влево; расстояние, м) с камеры
    bumper: int = 0           # биты: 1 левый, 2 правый
    pir: int = 0              # датчик сзади
    quiet: bool = False       # тихие часы
    ir: int = 0               # биты: 1 левый, 2 центр, 4 правый
    yaw: float | None = None  # курс с IMU, рад, + влево; None: датчика нет
    stall: int = 0            # STM32: заклинило колесо
    turned: bool = False  # STM32 закончил заданный поворот


@dataclass
class Action:
    left: int = 0             # -1000..1000, как в кадре M
    right: int = 0
    squeak: bool = False
    tail: int = 0             # как в кадре W: 0 стоп, 1 виляние, 2 рывки
    state: str = "sleep"
    rotate: tuple | None = None  # (номер поворота, градусы; + влево)


UNSTICK_S = 0.5      # отъезд после заклинивания
STUCK_WINDOW_S = 20.0
STUCK_COUNT = 3      # столько заклиниваний за окно: застряли, моторы не мучаем


class Stall:
    """Фронт флага stall и счётчик частых заклиниваний."""

    def __init__(self):
        self.was = 0
        self.times = []
        self.wheels = (0, 0)  # последняя ненулевая команда
        self.back = (0, 0)

    def check(self, now, stall):
        """None, "back" (отъехать: self.back) или "stuck"."""
        new, self.was = stall and not self.was, stall
        if not new:
            return None
        self.times = [t for t in self.times if now - t < STUCK_WINDOW_S] + [now]
        if len(self.times) >= STUCK_COUNT:
            self.times = []
            return "stuck"
        # Ехали назад - вперёд; вперёд или крутились на месте - назад.
        speed = 400 if sum(self.wheels) < 0 else -400
        self.back = (speed, speed)
        return "back"

    def remember(self, left, right):
        if left or right:
            self.wheels = (left, right)


SCENARIOS = ("mouse", "ambush", "curious")
WEIGHTS = (3, 1, 1)  # как часто их выбирает "mix"


@dataclass
class Config:
    flee_dist: float = 0.6    # кот ближе - удираем
    moved: float = 0.08       # сдвиг кота за 0,5 с, м: "шевелится"
    bored: float = 30.0       # кот не шевелится - конец игры
    lost: float = 20.0        # сколько искать пропавшего кота
    max_play: float = 600.0   # длительность одной игры
    rest: float = 300.0       # отдых после игры
    catch_every: int = 4      # примерно каждый N-й подход даём поймать
    lurk: float = 12.0        # сколько сидим в засаде; меньше bored


class CatAI:
    def __init__(self, config=None, rng=None, scenario="mouse"):
        if scenario != "mix" and scenario not in SCENARIOS:
            raise ValueError(scenario)
        self.wanted = scenario
        self.scenario = "mouse" if scenario == "mix" else scenario
        self.steps = []           # манёвр засады: (левое, правое, секунды)
        self.cfg = config or Config()
        self.rng = rng or random.Random()
        self.state, self.since, self.until = "sleep", 0.0, 0.0
        self.awake_at = 0.0       # раньше этого времени не просыпаемся
        self.play_from = 0.0
        self.seen = None          # (время, угол, расстояние)
        self.ref = None           # точка отсчёта движения кота
        self.active_at = -1e9     # когда кот последний раз шевелился
        self.still_from = 0.0     # с какого времени стоим
        self.turn = 1             # куда отворачивать: 1 влево, -1 вправо
        self.squeak = False
        self.stall = Stall()

    def enter(self, state, now, duration=0.0):
        rounds = ("look", "search")
        if state in rounds and self.state not in rounds:
            self._pick()  # новый круг игры - новый сценарий в "mix"
        self.state, self.since, self.until = state, now, now + duration

    def _pick(self):
        if self.wanted == "mix":
            self.scenario = self.rng.choices(SCENARIOS, WEIGHTS)[0]

    def _hide(self, now, bearing):
        """Отвернуться, отбежать, свернуть "за угол" и встать хвостом к коту.

        Карты нет, поэтому это счисление по времени: скрылся ли робот на самом
        деле, неизвестно.
        """
        away = math.atan2(math.sin(bearing + math.pi), math.cos(bearing + math.pi))
        side = self.rng.choice((-1, 1))
        quarter = math.pi / 2 / 4.0  # 90 градусов при 600 на колёсах

        def spin(t, seconds):
            return -600 * t, 600 * t, seconds

        self.steps = [spin(1 if away > 0 else -1, abs(away) / 4.0),
                      (600, 600, self.rng.uniform(1.0, 1.8)),
                      spin(side, quarter),
                      (500, 500, 0.8),
                      spin(-side, quarter)]
        self.enter("hide", now, self.steps[0][2])

    def _watch_cat(self, now, cat, still):
        """Движение кота судим только стоя: на ходу смещается всё."""
        if cat:
            self.seen = (now, *cat)
        if not still or not cat:
            self.ref = None
            return
        x, y = cat[1] * math.cos(cat[0]), cat[1] * math.sin(cat[0])
        if self.ref is None:
            self.ref = (now, x, y)
        elif now - self.ref[0] >= 0.5:
            if math.hypot(x - self.ref[1], y - self.ref[2]) > self.cfg.moved:
                self.active_at = now
            self.ref = (now, x, y)

    def _flee(self, now, bearing):
        # Разворот прочь от кота, потом рывок по дуге.
        self.turn = -1 if bearing > 0 else 1
        away = bearing + self.turn * math.pi + self.rng.uniform(-0.6, 0.6)
        away = math.atan2(math.sin(away), math.cos(away))
        self.turn = 1 if away > 0 else -1
        self.enter("turn", now, abs(away) / 4.0)

    def update(self, now, obs):
        cfg = self.cfg
        still = now - self.still_from > 0.3
        self._watch_cat(now, obs.cat, still)
        # SR602 смотрит назад и срабатывает от собственной езды.
        pir = obs.pir and now - self.still_from > 3.0
        active = now - self.active_at < 1.0
        in_state = now - self.since
        visible = obs.cat is not None
        self.squeak = False
        action = Action()
        stall = self.stall.check(now, obs.stall)

        if obs.quiet:
            if self.state != "sleep":
                self.enter("sleep", now)
        elif obs.bumper:
            self.turn = 1 if obs.bumper & 2 else -1
            if self.state != "sleep":
                self.enter("escape", now, 1.5)
        elif stall == "stuck" and self.state != "sleep":
            self.awake_at = now + 60.0
            self.enter("sleep", now)
        elif stall == "back" and self.state != "sleep":
            self.turn = self.rng.choice((-1, 1))
            self.enter("unstick", now, UNSTICK_S)
        elif obs.ir and self.state == "dash":
            # STM32 не пустит вперёд: отворачиваем от препятствия.
            self.turn = -1 if obs.ir & 1 else 1 if obs.ir & 4 else self.turn
            self.enter("escape", now, 0.6)
        elif self.state == "sleep":
            # Спящего кота не трогаем: нужен движущийся.
            if now >= self.awake_at and (active or pir):
                self.play_from = self.active_at = now
                self.squeak = True
                if not visible:
                    self.enter("search", now)
                elif self.wanted == "mouse":
                    self.enter("tease", now, 2.0)
                else:
                    self.enter("look", now)  # навестись и начать сценарий
        elif now - self.play_from > cfg.max_play or now - self.active_at > cfg.bored:
            # Долгая игра - долгий отдых; кот отвлёкся - короткая пауза.
            tired = now - self.play_from > cfg.max_play
            self.awake_at = now + (cfg.rest if tired else 30.0)
            self.enter("sleep", now)
        elif self.state == "unstick":
            if now >= self.until:
                self.enter("escape", now, 0.8)
        elif self.state == "turn":
            if now >= self.until:
                self.enter("dash", now, self.rng.uniform(0.6, 1.2))
        elif self.state in ("dash", "escape"):
            if now >= self.until:
                self.enter("look", now)
        elif self.state == "caught":
            if now >= self.until:
                self._flee(now, self.seen[1] if self.seen else 0.0)
        elif self.state == "hide":
            # Препятствие обрывает прямой участок: дальше поворот.
            blocked = obs.ir and sum(self.steps[0][:2]) > 0
            if now >= self.until or blocked:
                self.steps.pop(0)
                if self.steps:
                    self.enter("hide", now, self.steps[0][2])
                else:
                    self.enter("lurk", now, cfg.lurk)
        elif self.state == "lurk":
            # Кот сзади виден только датчику PIR. Подкрался - мышь убегает
            # вперёд, то есть от него.
            if visible and obs.cat[1] < cfg.flee_dist:
                self._flee(now, obs.cat[0])
            elif pir:
                self.active_at = now
                self.squeak = self.rng.random() < 0.3  # засада не должна пищать всегда
                self.turn = self.rng.choice((-1, 1))
                self.enter("dash", now, self.rng.uniform(0.6, 1.2))
            elif now >= self.until:
                self.enter("search", now)  # не пришёл: оглянуться
        elif not visible:
            if self.state != "search" and now - self.seen_time() > 1.0:
                self.enter("search", now)
            elif self.state == "search" and now - max(self.seen_time(), self.since) > cfg.lost:
                self.awake_at = now + 30.0
                self.enter("sleep", now)
        elif obs.cat[1] < cfg.flee_dist:
            if self.rng.random() < 1 / cfg.catch_every:
                self.squeak = True
                self.enter("caught", now, 3.0)
            elif self.scenario == "ambush" and self.state in ("look", "search"):
                self._hide(now, obs.cat[0])  # засада - тоже бегство
            else:
                self._flee(now, obs.cat[0])
        elif self.state in ("search", "look"):
            if self.scenario == "ambush":
                self._hide(now, obs.cat[0])
            elif abs(obs.cat[0]) < 0.25:
                if self.scenario == "curious":
                    self.squeak = True
                    self.enter("gaze", now, 2.0)
                else:
                    self.enter("tease", now, self.rng.uniform(1.0, 4.0))
        elif self.state == "gaze" and now >= self.until:
            self.enter("back", now, 0.7)
        elif self.state == "back" and now >= self.until:
            # Пауза, иначе любопытный пятится без остановки.
            self.enter("wait", now, self.rng.uniform(3.0, 6.0))
        elif self.state == "wait" and now >= self.until:
            self.enter("look", now)
        elif self.state == "tease" and now >= self.until:
            self.squeak = self.rng.random() < 0.3
            self.turn = self.rng.choice((-1, 1))
            self.enter("twitch", now, 0.25)
        elif self.state == "twitch" and now >= self.until:
            self.enter("tease", now, self.rng.uniform(1.0, 4.0))

        action.left, action.right = self._wheels(now, obs)
        if action.left or action.right:
            self.still_from = now
        self.stall.remember(action.left, action.right)
        action.squeak, action.state = self.squeak, self.state
        action.tail = {"tease": 1, "caught": 1, "lurk": 2}.get(self.state, 0)
        return action

    def seen_time(self):
        return self.seen[0] if self.seen else -1e9

    def _wheels(self, now, obs):
        t = self.turn
        if self.state == "sleep":
            # Раз в минуту тихо оглядеться: камера не видит по бокам.
            peek = (not obs.quiet and now >= self.awake_at
                    and (now - self.since) % 60.0 > 59.0)
            return (-300, 300) if peek else (0, 0)
        if self.state == "unstick":
            return self.stall.back
        if self.state == "hide":
            return self.steps[0][:2]
        if self.state == "back":
            return -400, -400  # сзади ни бампера, ни ИК: только коротко
        if self.state == "turn":
            return -600 * t, 600 * t
        if self.state == "dash":
            return (500, 850) if t > 0 else (850, 500)
        if self.state == "escape":  # STM32 уже отъехал, доворачиваем
            return -500 * t, 500 * t
        if self.state == "twitch":
            return -350 * t, 350 * t
        if self.state in ("search", "look"):
            if obs.cat:
                side = 1 if obs.cat[0] > 0 else -1
                return (-300 * side, 300 * side) if abs(obs.cat[0]) >= 0.25 else (0, 0)
            # Рывками: стоя проверяем PIR и даём камере навестись.
            if (now - self.since) % 5.0 < 1.0:
                side = 1 if not self.seen or self.seen[1] > 0 else -1
                return -350 * side, 350 * side
        return 0, 0
