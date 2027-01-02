"""Режим "Исследователь": ездить, останавливаться, осматриваться. Без ввода-вывода."""
from dataclasses import replace

from find_cat import FindCat

EXPLORE_S = 600.0   # длительность обхода
LOOK_S = 3.0        # медленному детектору нужно несколько кадров
SETTLE_S = 0.5      # после поворота кадр ещё смазан


class Explore(FindCat):
    give_up, look_s = EXPLORE_S, LOOK_S

    def update(self, now, obs):
        return super().update(now, replace(obs, cat=None))

    def looking(self, now):
        return self.state == "look" and now - self.since >= SETTLE_S
