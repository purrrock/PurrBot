"""Режим "Найди кота". Без ввода-вывода, время передаётся снаружи."""
import random

from cat_ai import Action

GIVE_UP_S = 180.0
STEPS = 8           # поворотов на месте до переезда
TURN_S, LOOK_S = 0.4, 1.2
TURN, FWD = 350, 450


class FindCat:
    def __init__(self, rng=None):
        self.rng = rng or random.Random()
        self.start = None
        self.state, self.since, self.length = "look", 0.0, LOOK_S
        self.side, self.steps = 1, 0
        self.first = self.last = None  # с какого и по какое время виден кот
        self.cat = None

    def enter(self, state, now, length=0.0):
        self.state, self.since, self.length = state, now, length

    def update(self, now, obs):
        if self.start is None:
            self.start, self.since = now, now
        if obs.cat:
            if self.last is None or now - self.last > 0.6:
                self.first = now
            self.last, self.cat = now, obs.cat
        seen = self.last is not None and now - self.last <= 0.6
        over = now - self.since >= self.length

        if self.state in ("found", "failed"):
            pass
        elif now - self.start > GIVE_UP_S:
            self.enter("failed", now)
        elif seen:
            # Подтверждаем: один кадр может быть ошибкой.
            sure = self.last - self.first >= 0.5
            if sure and abs(self.cat[0]) < 0.25:
                self.enter("found", now)
            elif sure and (self.state != "aim" or over):
                self.side = 1 if self.cat[0] > 0 else -1
                self.enter("aim", now, 0.15)
            elif not sure:
                self.enter("check", now)
        elif obs.bumper:
            self.side = 1 if obs.bumper == 2 else -1  # от удара прочь
            self.enter("turn", now, 0.8)
        elif self.state == "drive" and obs.ir:
            # Отворачиваем от препятствия: слева - вправо и наоборот.
            self.side = -1 if obs.ir & 1 else 1 if obs.ir & 4 else self.rng.choice((-1, 1))
            self.enter("turn", now, 0.6)
        elif self.state in ("check", "aim"):
            self.enter("look", now, LOOK_S)
        elif over and self.state == "turn":
            self.enter("look", now, LOOK_S)
        elif over and self.state == "drive":
            self.steps = 0
            self.enter("look", now, LOOK_S)
        elif over and self.state == "look":
            self.steps += 1
            if self.steps > STEPS and not obs.ir:
                self.enter("drive", now, self.rng.uniform(1.5, 3.5))
            else:
                self.enter("turn", now, TURN_S)

        act = Action(state=self.state)
        if self.state in ("turn", "aim") and not (self.state == "aim" and now - self.since >= self.length):
            act.left, act.right = -TURN * self.side, TURN * self.side
        elif self.state == "drive":
            act.left = act.right = FWD
        return act
