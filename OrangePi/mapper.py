"""Карта комнаты по энкодерам, гироскопу, трём ToF, бамперу и камере. Без ввода-вывода."""
import math

CELL = 0.05                      # м
PULSE = math.pi * 0.065 / 20     # колесо 65 мм, диск 20 прорезей
TOF_ANGLES = (0.5, 0.0, -0.5)    # левый, центр, правый, рад; проверить на шасси
TOF_MAX = 1.2                    # дальше VL53L0X не доверяем
SAME = 0.3                       # м; радиус слияния растёт с дальностью


class Mapper:
    def __init__(self, x=0.0, y=0.0, a=0.0):
        self.x, self.y, self.a = x, y, a
        self.grid = {}           # (i, j) -> вес: >0 занято, <0 свободно
        self.objects = []        # [x, y, название, вес]

    def move(self, left, right, yaw):
        """Импульсы колёс со знаком команды (датчик направления не знает) и курс, рад."""
        d = (left + right) / 2 * PULSE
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

    def tof(self, ranges):
        """Метры от центра робота по каждому датчику; None - пусто."""
        for angle, r in zip(TOF_ANGLES, ranges):
            reach = TOF_MAX if r is None else r
            for n in range(max(0, int((reach - 0.1) / CELL))):
                self._mark(self._point(angle, 0.1 + n * CELL), -1)
            if r is not None:
                self._mark(self._point(angle, r), 3)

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
                return
        self.objects.append([x, y, label, w])
