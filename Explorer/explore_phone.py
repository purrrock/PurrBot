"""Журнал находок камерой телефона (пока без робота и карты).

Нужны рядом detect_phone2.py и journal.py, модель yolov8n-oiv7.onnx -
рядом или в «Загрузках». Запуск: python explore_phone.py
"""
import json
import shutil
import subprocess
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit

import cv2
import numpy as np

import detect_phone2 as D
from journal import Journal

HERE = Path(__file__).resolve().parent
MODEL = HERE / "yolov8n-oiv7.onnx"
if not MODEL.exists():
    MODEL = Path.home() / "storage/downloads/yolov8n-oiv7.onnx"

# Страница камеры из detect_phone2 плюс поле "место" и ссылка на журнал.
PAGE = D.PAGE.replace(
    '<p id="s">',
    '<p>Место: <input id="place" value="комната"> '
    '<a href="/report" style="color:#8cf">Журнал</a></p><p id="s">'
).replace(
    "fetch('/detect',",
    "fetch('/detect?place=' + encodeURIComponent("
    "document.getElementById('place').value.trim()),")

REPORT = """<!doctype html><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Журнал находок</title>
<style>body{font:16px sans-serif;margin:8px}div{display:flex;gap:8px;margin:8px 0}
img{width:96px;height:96px;object-fit:contain;background:#ddd}</style>
<a href="/">Камера</a><main id="m"></main>
<script>
const m = document.getElementById('m');
function el(tag, text, parent) {
  const e = document.createElement(tag);
  e.textContent = text; parent.append(e); return e;
}
async function edit(body) {
  await fetch('/edit', {method: 'POST',
    headers: {'Content-Type': 'application/json'}, body: JSON.stringify(body)});
  load();
}
async function load() {
  const items = (await (await fetch('/items')).json()).filter(i => !i.hidden);
  m.replaceChildren();
  for (const place of new Set(items.map(i => i.place))) {
    el('h3', place, m);
    for (const i of items.filter(i => i.place === place)) {
      const row = el('div', '', m);
      el('img', '', row).src = `/crop/${i.id}.jpg?${i.score}`;
      const info = el('span', `${i.doubt ? '❓ ' : ''}${i.label} ×${i.count}, ` +
        `${Math.round(i.score * 100)}%, ${i.last} `, row);
      el('button', 'Исправить', info).onclick = () => {
        const label = prompt('Что это?', i.label);
        if (label) edit({id: i.id, label});
      };
      el('button', 'Ошибка', info).onclick = () => edit({id: i.id, hidden: true});
    }
  }
  if (!items.length) el('p', 'Пока пусто', m);
}
load();
</script>"""


def main():
    if not MODEL.exists():
        raise SystemExit("Нет файла yolov8n-oiv7.onnx")
    net = cv2.dnn.readNet(str(MODEL))
    journal = Journal(HERE / "explorer_log")

    class Handler(BaseHTTPRequestHandler):
        def reply(self, kind, body):
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            path = urlsplit(self.path).path
            if path in ("/", "/report"):
                page = PAGE if path == "/" else REPORT
                self.reply("text/html; charset=utf-8", page.encode())
            elif path == "/items":
                self.reply("application/json", json.dumps(journal.items).encode())
            elif path.startswith("/crop/"):
                name = path[6:]
                file = journal.folder / name
                if name.removesuffix(".jpg").isdigit() and file.exists():
                    self.reply("image/jpeg", file.read_bytes())
                else:
                    self.send_error(404)
            else:
                self.send_error(404)

        def do_POST(self):
            url = urlsplit(self.path)
            data = self.rfile.read(int(self.headers["Content-Length"]))
            if url.path == "/edit":
                if self.headers.get("Content-Type") != "application/json":
                    return self.send_error(400)
                e = json.loads(data)
                journal.edit(e["id"], e.get("label"), e.get("hidden"))
                return self.reply("application/json", b"{}")
            frame = cv2.imdecode(np.frombuffer(data, np.uint8), cv2.IMREAD_COLOR)
            if frame is None:
                return self.send_error(400)
            start = time.monotonic()
            boxes = D.detect(net, frame)
            ms = round((time.monotonic() - start) * 1000)
            place = parse_qs(url.query).get("place", ["комната"])[0]
            for item, (x, y, w, h, *_) in journal.add(place, boxes):
                crop = frame[max(0, int(y)):int(y + h) + 1,
                             max(0, int(x)):int(x + w) + 1]
                if crop.size:
                    ok, jpg = cv2.imencode(".jpg", crop)
                    (journal.folder / f"{item['id']}.jpg").write_bytes(jpg.tobytes())
            self.reply("application/json",
                       json.dumps({"boxes": boxes, "ms": ms}).encode())

        def log_message(self, *args):
            pass

    server = HTTPServer(("127.0.0.1", D.PORT), Handler)
    address = f"http://127.0.0.1:{D.PORT}"
    print(f"Откройте в браузере: {address}  (Ctrl+C - выход)")
    if shutil.which("termux-open-url"):
        subprocess.run(["termux-open-url", address])
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
