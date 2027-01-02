"""Режим "Найди кота". Без ввода-вывода, время передаётся снаружи."""
import math
import random

from cat_ai import UNSTICK_S, Action, Stall

GIVE_UP_S = 180.0
STEPS = 8           # поворотов на месте до переезда
TURN_S, LOOK_S = 0.4, 1.2
# Углы поворотов по гироскопу. Без него поворачиваем по времени.
STEP_DEG, BUMP_DEG, DODGE_DEG = 45, 90, 60
# Поворот по углу прерывается, если не успел: колёса стоят или буксуют.
TIMEOUT_S = 2.0
# Больший скачок курса за тик - не поворот: пауза в руках или обнуление.
MAX_JUMP = math.radians(45)
TURN, FWD = 350, 450
SEEN_S = 0.6        # после кадра ещё поворачиваемся к коту
SURE_S = 0.5        # непрерывный взгляд: один кадр, повторённый полсекунды
HOLD_S = 3.0        # дырка между кадрами медленного детектора; дольше — сброс


class FindCat:
    give_up, look_s = GIVE_UP_S, LOOK_S

    def __init__(self, rng=None):
        self.rng = rng or random.Random()
        self.start = None
        self.state, self.since, self.length = "look", 0.0, LOOK_S
        self.side, self.steps = 1, 0
        self.first = self.last = None  # с какого и по какое время виден кот
        self.hits = 0                   # отдельные кадры, не тики цикла
        self.cat = None
        self.yaw = None                 # курс на прошлом тике
        self.left_to_turn = None        # рад; None - поворот по времени
        self.stall = Stall()
        self.turn_no, self.turn_deg = 0, 0

    def enter(self, state, now, length=0.0):
        self.state, self.since, self.length = state, now, length
        self.left_to_turn = None

    def turn(self, now, seconds, degrees, yaw):
        self.enter("turn", now, seconds)
        if yaw is not None:
            self.length = TIMEOUT_S
            self.left_to_turn = math.radians(degrees)
            self.turn_no += 1
            self.turn_deg = degrees * self.side

    def _track(self, now, yaw):
        """Сколько ещё поворачивать: вычитаем пройденное с прошлого тика."""
        if self.left_to_turn is not None:
            if yaw is None:  # датчик пропал: доворачиваем ещё шаг по времени
                self.left_to_turn = None
                self.length = now - self.since + TURN_S
            elif self.yaw is not None:
                delta = math.remainder(yaw - self.yaw, math.tau)
                if abs(delta) < MAX_JUMP:
                    self.left_to_turn -= delta * self.side
        self.yaw = yaw

    def update(self, now, obs):
        if self.start is None:
            self.start, self.since = now, now
        if obs.cat:
            # Непрерывный взгляд копится в одном кадре. Новый кадр — это дырка
            # дольше SEEN_S. Дырка дольше HOLD_S — уже другой поиск.
            gap = None if self.last is None else now - self.last
            if gap is None or gap > HOLD_S:
                self.first, self.hits = now, 1
            elif gap > SEEN_S:
                self.hits += 1
            self.last, self.cat = now, obs.cat
        seen = self.last is not None and now - self.last <= SEEN_S
        self._track(now, obs.yaw)
        over = (now - self.since >= self.length
                or (obs.turned and self.state == "turn")
                or (self.left_to_turn is not None and self.left_to_turn <= 0))

        stall = self.stall.check(now, obs.stall)

        if self.state in ("found", "failed"):
            pass
        elif now - self.start > self.give_up or stall == "stuck":
            self.enter("failed", now)
        elif stall == "back":
            self.enter("unstick", now, UNSTICK_S)
        elif self.state == "unstick" and not obs.bumper:
            if over:
                self.side = self.rng.choice((-1, 1))
                self.turn(now, 0.8, BUMP_DEG, obs.yaw)
        elif seen:
            # Один короткий кадр может быть ошибкой.
            sure = self.hits >= 2 or self.last - self.first >= SURE_S
            if sure and abs(self.cat[0]) < 0.25:
                self.enter("found", now)
            elif sure and (self.state != "aim" or over):
                self.side = 1 if self.cat[0] > 0 else -1
                self.enter("aim", now, 0.15)
            elif not sure:
                self.enter("check", now)
        elif obs.bumper:
            self.side = 1 if obs.bumper == 2 else -1  # от удара прочь
            self.turn(now, 0.8, BUMP_DEG, obs.yaw)
        elif self.state == "drive" and obs.ir:
            # Отворачиваем от препятствия: слева - вправо и наоборот.
            self.side = -1 if obs.ir & 1 else 1 if obs.ir & 4 else self.rng.choice((-1, 1))
            self.turn(now, 0.6, DODGE_DEG, obs.yaw)
        elif self.state in ("check", "aim"):
            self.enter("look", now, self.look_s)
        elif over and self.state == "turn":
            self.enter("look", now, self.look_s)
        elif over and self.state == "drive":
            self.steps = 0
            self.enter("look", now, self.look_s)
        elif over and self.state == "look":
            self.steps += 1
            if self.steps > STEPS and not obs.ir:
                self.enter("drive", now, self.rng.uniform(1.5, 3.5))
            else:
                self.turn(now, TURN_S, STEP_DEG, obs.yaw)

        act = Action(state=self.state)
        if self.state in ("turn", "aim") and not (self.state == "aim" and now - self.since >= self.length):
            act.left, act.right = -TURN * self.side, TURN * self.side
            if self.state == "turn" and self.left_to_turn is not None:
                act.rotate = (self.turn_no, self.turn_deg)
        elif self.state == "drive":
            act.left = act.right = FWD
        elif self.state == "unstick":
            act.left, act.right = self.stall.back
        self.stall.remember(act.left, act.right)
        return act
