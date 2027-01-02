"""Карта комнаты по энкодерам, гироскопу, трём ToF, бамперу и камере. Ввод-вывод только в load и save."""
import json
import math
import os
import time
from pathlib import Path

CELL = 0.05                      # м
PULSE = math.pi * 0.065 / 20     # колесо 65 мм, диск 20 прорезей
TOF_ANGLES = (0.5, 0.0, -0.5)    # левый, центр, правый, рад; проверить на шасси
TOF_MAX = 1.2                    # дальше VL53L0X не доверяем
OFFSETS = [n * 0.025 for n in range(-3, 4)]
TURNS = [math.radians(n) for n in range(-2, 3)]
VIEW_HALF, VIEW_NEAR, VIEW_FAR = math.radians(60), 0.25, 1.2  # где предмет обязан быть виден
GONE = 8                         # кадров подряд без предмета - его убрали
SAME = 0.3                       # м; радиус слияния растёт с дальностью


class Mapper:
    def __init__(self, x=0.0, y=0.0, a=0.0):
        self.x, self.y, self.a = x, y, a
        self.grid = {}           # (i, j) -> вес: >0 занято, <0 свободно
        self.objects = []        # [x, y, название, вес]
        self.seen = {}           # (i, j) -> когда последний раз видели
        self.pending, self.fix, self.match = [], 0.0, True
        self.epoch = 0.0         # прибавить к now, чтобы получить время для seen
        self.path, self.saved, self.align, self.extra = None, False, False, {}

    def load(self, path, now=0.0):
        """Файл карты. Нет файла - карта пустая; испорченный откладываем в .bad."""
        self.path = Path(path)
        newest = 0.0
        if self.path.exists():
            try:
                d = json.loads(self.path.read_text(encoding="utf-8"))
                grid = {(i, j): v for i, j, v, _ in d["cells"]}
                seen = {(i, j): t for i, j, _, t in d["cells"] if t}
                objects = [list(o) for o in d["objects"]]
                self.x, self.y, self.a = d["pose"]
                self.grid, self.seen, self.objects = grid, seen, objects
                self.extra, self.saved, self.align = d.get("extra", {}), True, True
                newest = max(seen.values(), default=0.0)
            except (ValueError, KeyError, TypeError):
                os.replace(self.path, self.path.with_suffix(".bad"))
        # без сети часы платы могут отстать: время не должно идти назад
        self.epoch = max(time.time(), newest) - now

    def save(self):
        if not self.path:
            return
        if self.saved and not self.path.exists():   # файл удалили: забываем всё
            self.grid, self.seen, self.objects, self.pending = {}, {}, [], []
        cells = [[i, j, self.grid.get((i, j), 0), round(self.seen.get((i, j), 0))]
                 for i, j in self.grid.keys() | self.seen.keys()]
        tmp = self.path.with_suffix(".tmp")
        tmp.write_text(json.dumps({"pose": [self.x, self.y, self.a], "cells": cells,
                                   "objects": self.objects, "extra": self.extra}),
                       encoding="utf-8")
        os.replace(tmp, self.path)   # выключение посреди записи не портит карту
        self.saved = True

    def move(self, left, right, yaw):
        """Импульсы колёс со знаком команды (датчик направления не знает) и курс, рад."""
        d = (left + right) / 2 * PULSE
        if self.align:           # после включения гироскоп снова считает с нуля
            self.fix, self.align = self.a - yaw, False
        yaw += self.fix
        mid = self.a + math.remainder(yaw - self.a, math.tau) / 2
        self.x += d * math.cos(mid)
        self.y += d * math.sin(mid)
        self.a = yaw

    def _point(self, angle, dist):
        return (self.x + dist * math.cos(self.a + angle),
                self.y + dist * math.sin(self.a + angle))

    def _mark(self, point, delta):
        key = tuple(math.floor(v / CELL) for v in point)
        self.grid[key] = max(-8, min(8, self.grid.get(key, 0) + delta))

    def tof(self, ranges, now=0.0):
        """Метры от центра робота по каждому датчику; None - пусто.
        Лучи копятся и перед записью в карту сверяются с тем, что уже на ней."""
        for angle, r in zip(TOF_ANGLES, ranges):
            reach = TOF_MAX if r is None else r
            free = [self._point(angle, 0.1 + n * CELL)
                    for n in range(max(0, int((reach - 0.1) / CELL)))]
            self.pending.append((free, None if r is None else self._point(angle, r), now))
        if len(self.pending) >= 30:
            self.flush()

    def _wall(self, x, y):
        i, j = math.floor(x / CELL), math.floor(y / CELL)
        return any(self.grid.get(k, 0) >= 4
                   for k in ((i, j), (i + 1, j), (i - 1, j), (i, j + 1), (i, j - 1)))

    def _shift(self, p, dx, dy, da):
        x, y, c, s = p[0] - self.x, p[1] - self.y, math.cos(da), math.sin(da)
        return (self.x + dx + c * x - s * y, self.y + dy + s * x + c * y)

    def _correct(self):
        """Ищем малый сдвиг и поворот, при котором точки ToF лучше ложатся на стены."""
        hits = [h for _, h, _ in self.pending if h]
        if len(hits) < 8 or not self.match:
            return 0.0, 0.0, 0.0

        def score(d):
            fit = sum(self._wall(*self._shift(h, *d)) for h in hits)
            return fit - 20 * math.hypot(d[0], d[1]) - 20 * abs(d[2])  # зря не двигаемся

        best = max(((x, y, a) for x in OFFSETS for y in OFFSETS for a in TURNS), key=score)
        if score(best) - score((0.0, 0.0, 0.0)) < 2:
            return 0.0, 0.0, 0.0
        return tuple(v / 2 for v in best)  # половину: одному замеру не верим

    def flush(self):
        d = self._correct()
        for free, hit, now in self.pending:
            for p in free:
                p = self._shift(p, *d)
                self._mark(p, -1)
                self.seen[tuple(math.floor(v / CELL) for v in p)] = self.epoch + now
            if hit:
                p = self._shift(hit, *d)
                self._mark(p, 3)
                self.seen[tuple(math.floor(v / CELL) for v in p)] = self.epoch + now
        self.pending = []
        self.x, self.y, self.a = self.x + d[0], self.y + d[1], self.a + d[2]
        self.fix += d[2]

    def bump(self, angle, radius=0.1):
        self._mark(self._point(angle, radius + 0.01), 6)

    def see(self, label, bearing, dist):
        """Предмет от камеры: пеленг и грубая дальность. Повторы усредняются."""
        x, y = self._point(bearing, dist)
        w = 1 / max(dist, 0.2) ** 2          # вблизи измерению верим больше
        for o in self.objects:
            if o[2] == label and math.hypot(o[0] - x, o[1] - y) < SAME + 0.3 * dist:
                o[0] += (x - o[0]) * w / (o[3] + w)
                o[1] += (y - o[1]) * w / (o[3] + w)
                o[3] = min(o[3] + w, 200)
                o[4] = 0
                return
        self.objects.append([x, y, label, w, 0])

    def frame(self, found):
        """Один кадр: [(название, пеленг, дальность)]. Чего на месте нет, забываем."""
        for o in self.objects:
            o[4] += self._in_view(o)
        for label, bearing, dist in found:
            self.see(label, bearing, dist)      # увиденное обнуляет счётчик
        self.objects = [o for o in self.objects if o[4] < GONE]

    def _in_view(self, o):
        dx, dy = o[0] - self.x, o[1] - self.y
        dist = math.hypot(dx, dy)
        bearing = math.remainder(math.atan2(dy, dx) - self.a, math.tau)
        if not (VIEW_NEAR < dist < VIEW_FAR and abs(bearing) < VIEW_HALF):
            return False
        # за стеной или мебелью не видно - это не пропажа
        return not any(self._wall(self.x + dx * n * CELL / dist, self.y + dy * n * CELL / dist)
                       for n in range(2, int((dist - 0.25) / CELL)))
