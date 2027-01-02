"""Проверка YOLOX-Tiny камерой телефона: Termux считает, браузер показывает.

python detect_phone.py, затем открыть http://127.0.0.1:8000
"""
import json
import shutil
import subprocess
import time
import urllib.request
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

import cv2
import numpy as np

MODEL = Path(__file__).resolve().with_name("yolox_tiny.onnx")
URL = ("https://github.com/Megvii-BaseDetection/YOLOX/releases/download/"
       "0.1.1rc0/yolox_tiny.onnx")
SIZE, MIN_SCORE, PORT = 416, 0.4, 8000

NAMES = """person,bicycle,car,motorcycle,airplane,bus,train,truck,boat,traffic light,
fire hydrant,stop sign,parking meter,bench,bird,cat,dog,horse,sheep,cow,elephant,bear,
zebra,giraffe,backpack,umbrella,handbag,tie,suitcase,frisbee,skis,snowboard,sports ball,
kite,baseball bat,baseball glove,skateboard,surfboard,tennis racket,bottle,wine glass,
cup,fork,knife,spoon,bowl,banana,apple,sandwich,orange,broccoli,carrot,hot dog,pizza,
donut,cake,chair,couch,potted plant,bed,dining table,toilet,tv,laptop,mouse,remote,
keyboard,cell phone,microwave,oven,toaster,sink,refrigerator,book,clock,vase,scissors,
teddy bear,hair drier,toothbrush"""
NAMES = [n.strip() for n in NAMES.split(",")]

PAGE = """<!doctype html><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>YOLOX тест</title>
<style>body{margin:0;background:#000;color:#fff;font:16px sans-serif}
canvas{width:100%;display:block}p{margin:8px}</style>
<p id="s">Разрешите доступ к камере</p><canvas id="c"></canvas>
<script>
const v = document.createElement('video'), c = document.getElementById('c'),
      g = c.getContext('2d'), s = document.getElementById('s');
v.muted = true; v.playsInline = true;
async function step() {
  const k = Math.min(1, 640 / Math.max(v.videoWidth, v.videoHeight));
  const shot = document.createElement('canvas');
  shot.width = v.videoWidth * k; shot.height = v.videoHeight * k;
  shot.getContext('2d').drawImage(v, 0, 0, shot.width, shot.height);
  try {
    const blob = await new Promise(r => shot.toBlob(r, 'image/jpeg', 0.8));
    const res = await (await fetch('/detect', {method: 'POST', body: blob})).json();
    c.width = shot.width; c.height = shot.height;
    g.drawImage(shot, 0, 0);
    g.lineWidth = 3; g.font = 'bold 18px sans-serif';
    for (const [x, y, w, h, score, id, name] of res.boxes) {
      const text = `${id} ${name} ${Math.round(score * 100)}%`;
      g.strokeStyle = g.fillStyle = '#0f0';
      g.strokeRect(x, y, w, h);
      const ty = Math.max(0, y - 22);
      g.fillRect(x, ty, g.measureText(text).width + 8, 22);
      g.fillStyle = '#000'; g.fillText(text, x + 4, ty + 17);
    }
    s.textContent = `Найдено: ${res.boxes.length}, распознавание ${res.ms} мс`;
  } catch (e) { s.textContent = 'Нет связи с Termux: ' + e.message; }
  setTimeout(step, 50);
}
navigator.mediaDevices.getUserMedia({video: {facingMode: 'environment'}})
  .then(async stream => { v.srcObject = stream; await v.play(); step(); })
  .catch(e => s.textContent = 'Камера недоступна: ' + e.message);
</script>"""


def make_grid():
    cells, strides = [], []
    for stride in (8, 16, 32):
        n = SIZE // stride
        y, x = np.mgrid[:n, :n]
        cells.append(np.stack((x, y), -1).reshape(-1, 2))
        strides.append(np.full((n * n, 1), stride))
    return np.concatenate(cells), np.concatenate(strides)


def detect(net, frame, cells, strides):
    """Все объекты: [x, y, ширина, высота, уверенность, номер, название]."""
    k = SIZE / max(frame.shape[:2])
    small = cv2.resize(frame, None, fx=k, fy=k)
    canvas = np.full((SIZE, SIZE, 3), 114, np.uint8)
    canvas[:small.shape[0], :small.shape[1]] = small
    net.setInput(cv2.dnn.blobFromImage(canvas))
    out = net.forward()[0]
    probs = out[:, 4:5] * out[:, 5:]
    ids = probs.argmax(1)
    scores = probs[np.arange(len(ids)), ids]
    keep = scores >= MIN_SCORE
    xy = (out[keep, :2] + cells[keep]) * strides[keep] / k
    wh = np.exp(out[keep, 2:4]) * strides[keep] / k
    boxes = np.hstack((xy - wh / 2, wh)).tolist()
    ids, scores = ids[keep].tolist(), scores[keep].tolist()
    found = []
    # Убираем повторные рамки отдельно для каждого класса.
    for cls in set(ids):
        same = [i for i, c in enumerate(ids) if c == cls]
        best = cv2.dnn.NMSBoxes([boxes[i] for i in same],
                                [scores[i] for i in same], MIN_SCORE, 0.45)
        for j in np.array(best).reshape(-1):
            i = same[int(j)]
            found.append([*boxes[i], scores[i], cls, NAMES[cls]])
    return found


def main():
    if not MODEL.exists():
        print("Скачиваю модель (около 20 МБ)...")
        part = MODEL.with_suffix(".part")
        urllib.request.urlretrieve(URL, part)
        part.replace(MODEL)
    net = cv2.dnn.readNet(str(MODEL))
    cells, strides = make_grid()

    class Handler(BaseHTTPRequestHandler):
        def reply(self, kind, body):
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            self.reply("text/html; charset=utf-8", PAGE.encode())

        def do_POST(self):
            data = self.rfile.read(int(self.headers["Content-Length"]))
            frame = cv2.imdecode(np.frombuffer(data, np.uint8), cv2.IMREAD_COLOR)
            if frame is None:
                return self.send_error(400)
            start = time.monotonic()
            boxes = detect(net, frame, cells, strides)
            ms = round((time.monotonic() - start) * 1000)
            self.reply("application/json",
                       json.dumps({"boxes": boxes, "ms": ms}).encode())

        def log_message(self, *args):
            pass

    server = HTTPServer(("127.0.0.1", PORT), Handler)
    address = f"http://127.0.0.1:{PORT}"
    print(f"Откройте в браузере: {address}  (Ctrl+C - выход)")
    if shutil.which("termux-open-url"):
        subprocess.run(["termux-open-url", address])
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
