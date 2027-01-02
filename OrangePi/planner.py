"""Куда ехать: много неизвестного или давно не смотрели. Путь по карте, без ввода-вывода."""
import math

from mapper import CELL

STEP = 2 * CELL            # клетка планировщика, м
FRESH_S, OLD_S = 60.0, 7 * 86400.0   # за неделю интерес дорастает до неизвестного
AROUND = [(i, j) for i in (-1, 0, 1) for j in (-1, 0, 1)]
VIEW = [(i, j) for i in range(-3, 4) for j in range(-3, 4)]


def centre(c):
    return ((c[0] + 0.5) * STEP, (c[1] + 0.5) * STEP)


def plan(mapper, now, banned):
    """(цель, путь из точек) или (None, [])."""
    walls = {(i // 2, j // 2) for (i, j), v in mapper.grid.items() if v >= 3}
    near = {(i + a, j + b) for i, j in walls for a, b in AROUND}  # запас на корпус
    seen = {}
    for (i, j), t in mapper.seen.items():
        key = (i // 2, j // 2)
        seen[key] = max(t, seen.get(key, 0.0))
    start = (math.floor(mapper.x / STEP), math.floor(mapper.y / STEP))
    known = [*seen, start]
    low = [min(c[n] for c in known) - 2 for n in (0, 1)]
    high = [max(c[n] for c in known) + 2 for n in (0, 1)]
    parent, dist, queue = {start: None}, {start: 0}, [start]
    for c in queue:                       # поиск в ширину; очередь растёт по ходу
        for a, b in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            n = (c[0] + a, c[1] + b)
            if (n not in parent and low[0] <= n[0] <= high[0] and low[1] <= n[1] <= high[1]
                    # из тесноты у стены выезжать можно
                    and n not in walls and (n not in near or dist[c] < 2)):
                parent[n], dist[n] = c, dist[c] + 1
                queue.append(n)

    def interest(c):
        if c not in dist:
            return 0.0                    # за стеной: не доехать
        if c not in seen:
            return 1.0
        # логарифм: 5 минут, час и сутки заметно различаются
        age = max(0.0, now - seen[c])
        return min(1.0, math.log1p(age / FRESH_S) / math.log1p(OLD_S / FRESH_S))

    value = {c: interest(c) for c in dist}
    best, goal = 0.0, None
    for c, d in dist.items():
        if d < 3 or any(math.dist(centre(c), b) < 0.3 for b in banned):
            continue
        score = sum(value.get((c[0] + i, c[1] + j), 0.0) for i, j in VIEW) / (1 + d * STEP)
        if score > best:
            best, goal = score, c
    path, c = [], goal
    while c and c != start:
        path.append(centre(c))
        c = parent[c]
    return (centre(goal) if goal else None), path[::-1]
