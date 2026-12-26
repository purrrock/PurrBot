"""Режим "Игра": найти кота, играть (CatAI), потерялся - искать снова.

Интерфейс как у FindCat и CatAI: update(время, Obs) -> Action.
"""
import random

from cat_ai import Action, CatAI
from find_cat import FindCat

GONE_S = 5.0    # столько кота не видно, чтобы идти искать
REST_S = 300.0  # пауза после неудачного поиска


class Play:
    def __init__(self, rng=None):
        self.rng = rng or random.Random()
        self.ai = CatAI(rng=self.rng, scenario="mix")
        self.finder = FindCat(rng=self.rng)
        self.seen = self.rest_until = 0.0

    def update(self, now, obs):
        if obs.cat:
            self.seen = now
        if obs.quiet:
            self.finder = None
        elif self.finder:
            act = self.finder.update(now, obs)
            if act.state == "failed":
                self.finder, self.rest_until = None, now + REST_S
                self.ai.awake_at = self.rest_until
            elif act.state == "found":
                # Нашли. Неподвижного кота CatAI не будит: ждёт движения.
                self.finder, self.seen = None, now
                self.ai.enter("sleep", now)
                act.squeak = True
            else:
                return act
            return act
        elif (self.ai.state == "sleep" and now - self.seen > GONE_S
              and now >= max(self.rest_until, self.ai.awake_at)):
            self.finder = FindCat(rng=self.rng)
            return Action(state="look")
        return self.ai.update(now, obs)
