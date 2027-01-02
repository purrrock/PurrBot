"""Поиск кота на кадре: YOLOX (ONNX) через OpenCV.

python vision.py фото.jpg   - проверить на снимке, результат в found.jpg
"""
import math
import os
import sys
import threading
import time
from pathlib import Path

import cv2
import numpy as np

MODEL = Path(__file__).with_name("yolox_tiny.onnx")
SIZE = 416
CAT = 15                  # класс "cat" в COCO
MIN_SCORE = 0.4
# Угол обзора по горизонтали; для другой камеры задайте PURRBOT_HFOV в градусах.
HFOV = math.radians(float(os.environ.get("PURRBOT_HFOV", 160)))
CAT_HEIGHT = 0.3          # м, для грубой оценки расстояния


class Detector:
    def __init__(self):
        if not MODEL.exists():
            raise SystemExit("нет модели: python get_model.py")
        self.net = cv2.dnn.readNet(str(MODEL))
        cells, strides = [], []
        for stride in (8, 16, 32):
            n = SIZE // stride
            y, x = np.mgrid[:n, :n]
            cells.append(np.stack((x, y), -1).reshape(-1, 2))
            strides.append(np.full((n * n, 1), stride))
        self.cells, self.strides = np.concatenate(cells), np.concatenate(strides)

    def find(self, frame):
        """Лучший кот: (x, y, ширина, высота, уверенность) или None."""
        k = SIZE / max(frame.shape[:2])
        small = cv2.resize(frame, None, fx=k, fy=k)
        canvas = np.full((SIZE, SIZE, 3), 114, np.uint8)
        canvas[:small.shape[0], :small.shape[1]] = small
        self.net.setInput(cv2.dnn.blobFromImage(canvas))
        out = self.net.forward()[0]
        scores = out[:, 4] * out[:, 5 + CAT]
        i = int(scores.argmax())
        if scores[i] < MIN_SCORE:
            return None
        cx, cy = (out[i, :2] + self.cells[i]) * self.strides[i] / k
        w, h = np.exp(out[i, 2:4]) * self.strides[i] / k
        return (float(cx - w / 2), float(cy - h / 2), float(w), float(h),
                float(scores[i]))


def locate(box, width):
    """Рамка -> (угол, + влево; расстояние, м)."""
    x, _, w, h, _ = box
    # Широкоугольный объектив: угол примерно пропорционален смещению от центра
    # (обычная формула через tan при 160° сильно врёт).
    per_px = HFOV / width
    height = min(h * per_px, math.radians(150))
    return -(x + w / 2 - width / 2) * per_px, CAT_HEIGHT / (2 * math.tan(height / 2))


def draw(frame, box):
    if box:
        x, y, w, h, score = box
        cv2.rectangle(frame, (int(x), int(y)), (int(x + w), int(y + h)), (0, 255, 0), 2)
        cv2.putText(frame, f"cat {score:.0%}", (int(x), max(20, int(y) - 5)),
                    cv2.FONT_HERSHEY_SIMPLEX, 0.7, (0, 255, 0), 2)
    return frame


class Camera:
    """Распознавание в своём потоке: главный цикл и пульс H не ждут."""

    def __init__(self, source):
        self.detector = Detector()
        self.explore = False  # True: все 601 класс вместо кота
        self.objects = None   # (время, рамки, кадр)
        self.net = None
        self.source = int(source) if source.isdigit() else source
        self.capture = cv2.VideoCapture(self.source)
        if not self.capture.isOpened():
            raise SystemExit(f"камера {source} не открылась")
        self.latest = None  # (время кадра, (угол, расстояние))
        self.shot = None
        self.jpeg = None    # последний обработанный кадр для страницы
        self.frame = None
        # Живая камера (сеть или USB/CSI) копит кадры в буфере: читаем всё время
        # и берём свежий. Видеофайл читаем по кадру, иначе он проскочит.
        self.live = (source.isdigit() or source.startswith("/dev/")
                     or "://" in source)
        if self.live:
            threading.Thread(target=self._grab, daemon=True).start()
        threading.Thread(target=self._run, daemon=True).start()

    def _grab(self):
        while True:
            ok, frame = self.capture.read()
            if ok:
                self.frame = frame
            else:
                time.sleep(1)
                self.capture.open(self.source)

    def _run(self):
        while True:
            if self.live:
                frame, self.frame = self.frame, None
                ok = frame is not None
            else:
                ok, frame = self.capture.read()
            if not ok:
                time.sleep(0.02)
                continue
            if self.explore:
                self._objects(frame)
                continue
            box = self.detector.find(frame)
            view = draw(frame, box)
            self.jpeg = cv2.imencode(".jpg", view)[1].tobytes()
            if box:
                self.shot = view
                # Время готовности: на медленной плате кадр иначе сразу "устарел".
                self.latest = (time.monotonic(), locate(box, frame.shape[1]))

    def _objects(self, frame):
        import oiv7
        if self.net is None:
            self.net = cv2.dnn.readNet(str(oiv7.MODEL))
        start = time.monotonic()
        boxes = oiv7.detect(self.net, frame)
        self.jpeg = cv2.imencode(".jpg", frame)[1].tobytes()
        self.objects = (start, boxes, frame)  # время съёмки, не готовности

    def crop(self, frame, box, path):
        x, y, w, h = (int(v) for v in box[:4])
        part = frame[max(0, y):y + h + 1, max(0, x):x + w + 1]
        if part.size:
            cv2.imwrite(str(path), part)

    def save(self, path):
        if self.shot is not None:
            cv2.imwrite(path, self.shot)


if __name__ == "__main__":
    image = cv2.imread(sys.argv[1])
    if image is None:
        raise SystemExit("не читается " + sys.argv[1])
    detector = Detector()
    start = time.monotonic()
    found = detector.find(image)
    print(f"{time.monotonic() - start:.2f} с;",
          f"кот {found[4]:.0%}, {locate(found, image.shape[1])}" if found else "кота нет")
    cv2.imwrite("found.jpg", draw(image, found))
