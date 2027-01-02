"""Журнал находок режима "Исследователь". Камеры и сети здесь нет."""
import json
import time
from collections import deque
from pathlib import Path

WINDOW, NEED = 5, 3   # класс должен быть на 3 кадрах из 5
# Что обычно бывает дома (названия классов Open Images). Правьте под себя.
# Остальное не выбрасывается, а помечается как сомнительное.
HOME = set("""Backpack|Bed|Book|Bookcase|Boot|Bottle|Bowl|Box|Cabinetry|Cat
Cat furniture|Chair|Clock|Clothing|Coffee cup|Computer keyboard|Computer monitor
Computer mouse|Couch|Curtain|Desk|Door|Footwear|Handbag|Headphones|Houseplant
Lamp|Laptop|Mobile phone|Mug|Pillow|Remote control|Shelf|Sock|Table|Television
Toy|Waste container|Window""".replace("\n", "|").split("|"))


class Journal:
    def __init__(self, folder):
        self.folder = Path(folder)
        self.folder.mkdir(parents=True, exist_ok=True)
        self.file = self.folder / "journal.json"
        self.items = (json.loads(self.file.read_text("utf-8"))
                      if self.file.exists() else [])
        self.place = None
        self.frames = deque(maxlen=WINDOW)

    def add(self, place, boxes):
        """Кадр: boxes как у detect(). Возвращает [(запись, рамка)],
        для которых нужно сохранить новую вырезку."""
        if place != self.place:
            self.place = place
            self.frames.clear()
        seen = {}   # класс -> [лучшая рамка, сколько штук в кадре]
        for box in boxes:
            best = seen.setdefault(box[6], [box, 0])
            best[1] += 1
            if box[4] > best[0][4]:
                best[0] = box
        self.frames.append(set(seen))
        crops, changed = [], False
        now = time.strftime("%Y-%m-%d %H:%M:%S")
        for name, (box, count) in seen.items():
            if sum(name in f for f in self.frames) < NEED:
                continue
            item = next((i for i in self.items
                         if i["place"] == place and i["name"] == name), None)
            if item is None:
                item = {"id": len(self.items) + 1, "place": place, "name": name,
                        "label": name, "score": 0, "count": 0, "first": now,
                        "doubt": name not in HOME, "hidden": False}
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
                    item["label"], item["doubt"] = label, False
                if hidden is not None:
                    item["hidden"] = hidden
                self.save()

    def save(self):
        part = self.file.with_suffix(".part")
        part.write_text(json.dumps(self.items, ensure_ascii=False, indent=1), "utf-8")
        part.replace(self.file)
