"""Управление с телефона: HTTP-сервер и разбор команд страницы.

Сервер работает в своём потоке и только складывает сообщения в очередь.
Кадры (и пульс H) шлёт главный цикл brain.py.
"""
import json
import queue
import socket
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

DRIVE_S = 0.4      # без новых запросов со страницы робот встаёт
STALE_S = 0.3      # старые сообщения (после зависания) выбрасываем
PAGE = Path(__file__).with_name("index.html")


class Control:
    """Сообщения страницы -> вызовы Brain. Без сети."""

    def __init__(self):
        self.driver = None  # чей джойстик сейчас ведёт
        self.latched = set()  # должны сначала отпустить джойстик
        self.last_n = {}

    def apply(self, brain, msg, now):
        who, n = msg["id"], msg["n"]
        if n <= self.last_n.get(who, -1):
            return  # запрос опоздал
        self.last_n[who] = n
        left, right = msg["l"], msg["r"]
        cmd = msg.get("cmd")
        if cmd == "squeak":
            brain.sound(1)
        if cmd in ("find", "play") and not msg["stop"]:
            self.driver = None
            (brain.find if cmd == "find" else brain.play)(now)
        elif msg["stop"]:
            brain.stop()
            self.driver = None
            self.latched.add(who)
        elif not (left or right):
            self.latched.discard(who)
            if self.driver == who:
                brain.drive(0, 0, 0, now)
                self.driver = None
        elif not brain.linked or (
                brain.telemetry and (brain.telemetry.posture or brain.telemetry.held)):
            self.latched.add(who)  # связь или пол вернутся - сами не поедем
        elif who not in self.latched:
            self.driver = who
            brain.drive(left, right, DRIVE_S, now)


def parse(raw: bytes) -> dict:
    d = json.loads(raw)
    clamp = lambda v: max(-1000, min(1000, int(v)))
    return {"id": str(d["id"])[:32], "n": int(d["n"]), "l": clamp(d["l"]),
            "r": clamp(d["r"]), "stop": bool(d.get("stop")),
            "cmd": str(d.get("cmd", ""))[:8]}


class HTTPServer(ThreadingHTTPServer):
    def handle_error(self, request, client_address):
        # Браузер закрыл соединение, не дождавшись ответа (страница ждёт
        # 0,5 с, обновлена или свёрнута): это не авария.
        if not isinstance(sys.exc_info()[1], ConnectionError):
            super().handle_error(request, client_address)


class Server:
    def __init__(self, host, port):
        self.inbox = queue.Queue()
        self._status = (0.0, {})
        self.camera = None
        web = self

        class Handler(BaseHTTPRequestHandler):
            timeout = 2

            def reply(self, code, ctype, body):
                self.send_response(code)
                self.send_header("Content-Type", ctype)
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Cache-Control", "no-store")
                self.end_headers()
                self.wfile.write(body)

            def do_GET(self):
                if self.path.split("?")[0] == "/cam.jpg":
                    jpeg = web.camera.jpeg if web.camera else None
                    if not jpeg:
                        return self.send_error(404)
                    return self.reply(200, "image/jpeg", jpeg)
                if self.path != "/":
                    return self.send_error(404)
                self.reply(200, "text/html; charset=utf-8", PAGE.read_bytes())

            def do_POST(self):
                # JSON-тип не даёт чужим сайтам слать команды из браузера
                if (self.path != "/drive"
                        or self.headers.get("Content-Type") != "application/json"):
                    return self.send_error(404)
                try:
                    size = int(self.headers["Content-Length"])
                    if not 0 < size <= 256:
                        raise ValueError
                    msg = parse(self.rfile.read(size))
                except (ValueError, KeyError, TypeError):
                    return self.send_error(400)
                web.inbox.put((time.monotonic(), msg))
                self.reply(200, "application/json",
                           json.dumps(web.status()).encode())

            def log_message(self, *args):
                pass

        self.http = HTTPServer((host, port), Handler)
        self.control = Control()
        threading.Thread(target=self.http.serve_forever, daemon=True).start()

    def status(self):
        at, data = self._status
        return {**data, "alive": time.monotonic() - at < 0.5}

    def poll(self, brain, now):
        """Из главного цикла."""
        self.camera = brain.camera
        while not self.inbox.empty():
            at, msg = self.inbox.get()
            if now - at < STALE_S:
                self.control.apply(brain, msg, now)
        t = brain.telemetry
        data = {"linked": brain.linked, "find": brain.find_state,
                "wheels": brain.wheels()}
        if t:
            data.update(bumpers=t.bumpers, fault=t.fault, vbat=t.vbat_mv,
                        source=t.source, pir=t.pir, ir=t.ir,
                        posture=t.posture, yaw=t.yaw, held=t.held, stall=t.stall)
        self._status = (now, data)


def lan_address():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        try:
            s.connect(("192.0.2.1", 9))  # ничего не отправляет
            return s.getsockname()[0]
        except OSError:
            return "localhost"
