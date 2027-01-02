"""Режим "Исследователь": ехать в неизвестное и давно не виденное, осматриваться. Без ввода-вывода."""
import math
from dataclasses import replace

from cat_ai import UNSTICK_S, Action
from find_cat import FWD, TURN, FindCat
from planner import plan

EXPLORE_S = 600.0   # длительность обхода
LOOK_S = 3.0        # медленному детектору нужно несколько кадров
SETTLE_S = 0.5      # после поворота кадр ещё смазан
DRIVE_S = 6.0       # потом остановка, чтобы осмотреться
GOAL_S = 25.0       # не доехали за это время - цель пока недоступна
IDLE_S, IDLE_M = 25.0, 0.3  # столько топчемся на месте - выбираемся вслепую


class Explore(FindCat):
    give_up, look_s = EXPLORE_S, LOOK_S
    mapper = None   # без карты обход случайный, как раньше
    escaping = False

    def __init__(self, rng=None):
        super().__init__(rng)
        self.goal, self.path, self.goal_since = None, [], 0.0
        self.banned = []  # [(когда, точка)]
        self.anchor, self.moved_at = None, 0.0
        self.forward = False  # прошлая команда вела вперёд

    def update(self, now, obs):
        if self.mapper is None:
            return super().update(now, replace(obs, cat=None))
        if self.start is None:
            self.start, self.since = now, now
        stall = self.stall.check(now, obs.stall)
        age = now - self.since
        pos = (self.mapper.x, self.mapper.y)
        if self.anchor is None or math.dist(pos, self.anchor) > IDLE_M:
            self.anchor, self.moved_at = pos, now
        if self.state == "failed" or now - self.start > self.give_up or stall == "stuck":
            self.state, self.goal = "failed", None
        elif stall == "back":
            self._ban(now)
            self.enter("unstick", now, UNSTICK_S)
        elif now - self.moved_at > IDLE_S and self.state not in ("turn", "escape"):
            self._ban(now)
            self.moved_at = now
            self.side = self.rng.choice((-1, 1))
            self.enter("turn", now, self.rng.uniform(0.4, 1.6))
            self.escaping = True
        # при повороте на месте ИК видит стены сбоку - это не препятствие на пути
        elif obs.bumper or (self.forward and obs.ir):
            hit = obs.bumper or obs.ir
            self.side = -1 if hit & 1 else 1
            for bit, angle in ((1, 0.6), (2, 0.0), (4, -0.6)):
                if obs.ir & bit:
                    self.mapper.bump(angle, 0.22)   # чтобы путь обходил это место
            self._ban(now)
            self.escaping = True
            self.enter("turn", now, 0.4)
        elif self.state in ("turn", "unstick"):
            # с любым ИК прошивка вперёд не пустит: крутимся, пока не освободится
            if age >= self.length and not (self.escaping and obs.ir and age < 3.0):
                if self.escaping:
                    self.escaping = False
                    self.enter("escape", now, 2.0)
                else:
                    self.enter("look", now, LOOK_S)
        elif self.state == "escape" and (age >= self.length or (self.forward and obs.ir)):
            self.enter("look", now, LOOK_S)
        elif self.state == "look" and age >= self.length:
            self._choose(now)
            self.enter("drive", now, DRIVE_S)
        elif self.state == "drive" and (age >= self.length or not self.path):
            self.enter("look", now, LOOK_S)

        act = Action(state=self.state)
        if self.state == "turn":
            act.left, act.right = -TURN * self.side, TURN * self.side
        elif self.state == "unstick":
            act.left, act.right = self.stall.back
        elif self.state == "drive":
            act.left, act.right = self._follow(now)
        elif self.state == "escape":
            act.left = act.right = FWD
        self.forward = act.left > 0 and act.right > 0
        self.stall.remember(act.left, act.right)
        return act

    def _ban(self, now):
        if self.goal:
            self.banned.append((now, self.goal))
        self.goal, self.path = None, []

    def _choose(self, now):
        self.banned = [b for b in self.banned if now - b[0] < 90]
        if self.goal and now - self.goal_since > GOAL_S:
            self._ban(now)
        goal, self.path = plan(self.mapper, self.mapper.epoch + now, [p for _, p in self.banned])
        if not goal:
            self.side = self.rng.choice((-1, 1))
        if not self.goal or not goal or math.dist(goal, self.goal) > 0.3:
            self.goal_since = now
        self.goal = goal

    def _follow(self, now):
        m = self.mapper
        while self.path and math.dist((m.x, m.y), self.path[0]) < 0.12:
            self.path.pop(0)
        if not self.path:
            if not self.goal:
                return -TURN * self.side, TURN * self.side  # пути нет: оглядеться
            self.goal = None
            return 0, 0
        x, y = self.path[min(1, len(self.path) - 1)]
        error = math.remainder(math.atan2(y - m.y, x - m.x) - m.a, math.tau)
        if abs(error) > 0.4:
            side = 1 if error > 0 else -1
            return -TURN * side, TURN * side
        steer = round(300 * error)
        return FWD - steer, FWD + steer

    def looking(self, now):
        return self.state == "look" and now - self.since >= SETTLE_S
