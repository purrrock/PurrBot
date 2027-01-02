"""Журнал находок режима "Исследователь". Камеры и сети здесь нет."""
import json
import time
from collections import defaultdict, deque
from pathlib import Path

WINDOW, NEED = 5, 3   # класс должен быть на 3 кадрах из 5


class Journal:
    def __init__(self, folder):
        # folder=None: только в памяти (симулятор).
        self.folder = Path(folder) if folder else None
        if folder:
            self.folder.mkdir(parents=True, exist_ok=True)
        self.file = self.folder / "journal.json" if folder else None
        self.items = (json.loads(self.file.read_text("utf-8"))
                      if self.file and self.file.exists() else [])
        self.frames = defaultdict(lambda: deque(maxlen=WINDOW))  # по местам

    def add(self, place, boxes):
        """Кадр: boxes как у detect(). Возвращает [(запись, рамка)],
        для которых нужно сохранить новую вырезку."""
        frames = self.frames[place]
        seen = {}   # класс -> [лучшая рамка, сколько штук в кадре]
        for box in boxes:
            best = seen.setdefault(box[6], [box, 0])
            best[1] += 1
            if box[4] > best[0][4]:
                best[0] = box
        frames.append(set(seen))
        crops, changed = [], False
        now = time.strftime("%Y-%m-%d %H:%M:%S")
        for name, (box, count) in seen.items():
            if sum(name in f for f in frames) < NEED:
                continue
            item = next((i for i in self.items
                         if i["place"] == place and i["name"] == name), None)
            if item is None:
                item = {"id": len(self.items) + 1, "place": place, "name": name,
                        "label": name, "score": 0, "count": 0, "first": now,
                        "hidden": False}
                self.items.append(item)
            item["last"] = now
            item["count"] = max(item["count"], count)
            if box[4] > item["score"]:
                item["score"] = round(box[4], 3)
                crops.append((item, box))
            changed = True
        if changed:
            self.save()
        return crops

    def edit(self, item_id, label=None, hidden=None):
        """Исправить подпись или скрыть ошибку (скрытое не появится снова)."""
        for item in self.items:
            if item["id"] == item_id:
                if label:
                    item["label"] = label
                if hidden is not None:
                    item["hidden"] = hidden
                self.save()

    def save(self):
        if not self.file:
            return
        part = self.file.with_suffix(".part")
        part.write_text(json.dumps(self.items, ensure_ascii=False, indent=1), "utf-8")
        part.replace(self.file)
