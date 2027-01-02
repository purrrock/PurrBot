"""Симулятор в браузере: считает Python (sim.World), страница только рисует."""
import json
import threading
import time
from http.server import BaseHTTPRequestHandler
from pathlib import Path

import sim
from mapper import CELL
from web import HTTPServer

MAP_FILE = Path(__file__).with_name("explorer_map.flat.json")
PAGE = Path(__file__).with_name("sim.html")
SCENARIO = {"ambush": "ambush", "curious": "curious", "mix": "mix"}
MODES = ("cat", *SCENARIO, "find", "play", "explore")


class Session:
    def __init__(self, mode="cat", seed=None):
        self.lock = threading.Lock()
        self.seed, self.speed = seed, 1
        self.items, self.grabbed = [], None
        self.restart(mode)

    def restart(self, mode):
        if getattr(self, "world", None) and self.world.explore:
            self.world.save()
        self.mode = mode
        self.world = sim.World(self.seed, find=mode == "find", play=mode == "play",
                               explore=mode == "explore", items=self.items,
                               map_file=MAP_FILE,
                               scenario=SCENARIO.get(mode, "mouse"))
        self.squeak_until = 0.0

    def step(self):
        with self.lock:
            for _ in range(self.speed):
                self.world.step()
                if self.world.action.squeak:
                    self.squeak_until = self.world.t + 0.8

    def command(self, d):
        with self.lock:
            if d.get("mode") in MODES:
                self.restart(d["mode"])
            if d.get("find"):
                self.mode = "find"
                self.world.find()
            if d.get("speed") in (1, 4, 16):
                self.speed = d["speed"]
            if "quiet" in d:
                self.world.quiet = bool(d["quiet"])
            cat = self.world.cat
            # Предметы: нажатие берёт ближайший или кладёт новый, тащим, отпускаем.
            for key in ("press", "move", "delete"):
                if key not in d:
                    continue
                x, y = map(float, d[key])
                near = next((i for i in self.items
                             if abs(i[0] - x) + abs(i[1] - y) < 0.15), None)
                free = not self.world.blocked(x, y, 0.03)
                if key == "delete" and near:
                    self.items.remove(near)
                elif key == "press":
                    self.grabbed = near
                    if not near and free and len(self.items) < 50:
                        self.grabbed = [x, y, str(d.get("name") or "Sock")[:30]]
                        self.items.append(self.grabbed)
                elif key == "move" and self.grabbed and free:
                    self.grabbed[:2] = x, y
            if "cat" in d:
                x, y = map(float, d["cat"])
                cat.held = True
                if not self.world.blocked(x, y, 0.15):
                    cat.x, cat.y = x, y
            if d.get("release"):
                cat.held = False

    def state(self):
        with self.lock:
            w, c = self.world, self.world.cat
            act = w.action
            return {
                "room": [w.room.w, w.room.h], "furniture": w.room.solids,
                "fov": sim.FOV, "r": sim.R, "t": w.t, "mode": self.mode,
                "robot": [w.x, w.y, w.a], "wheels": w.stm.wheels, "ir": w.ir(),
                "cat": [c.x, c.y], "items": self.items, "journal": w.journal.items,
                "mood": c.mood, "interest": c.interest,
                "action": act.state if act else "sleep",
                "tail": sim.tail_angle(w.stm.tail, w.t), "quiet": w.quiet,
                "squeak": w.t < self.squeak_until,
                "map": {"cell": CELL, "pose": [w.mapper.x, w.mapper.y, w.mapper.a],
                        "cells": [[i, j, v] for (i, j), v in w.mapper.grid.items() if v],
                        "objects": w.mapper.objects, "goal": w.ai.goal if w.explore and hasattr(w.ai, "goal") else None} if w.explore else None,
            }


def make_server(session, port, host="127.0.0.1"):
    class Handler(BaseHTTPRequestHandler):
        timeout = 2

        def reply(self, ctype, body):
            self.send_response(200)
            self.send_header("Content-Type", ctype)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            if self.path == "/":
                self.reply("text/html; charset=utf-8", PAGE.read_bytes())
            elif self.path == "/state":
                self.reply("application/json", json.dumps(session.state()).encode())
            else:
                self.send_error(404)

        def do_POST(self):
            # JSON-тип не даёт чужим сайтам слать команды из браузера
            if (self.path != "/cmd"
                    or self.headers.get("Content-Type") != "application/json"):
                return self.send_error(404)
            try:
                size = int(self.headers["Content-Length"])
                if not 0 < size <= 256:
                    raise ValueError
                session.command(json.loads(self.rfile.read(size)))
            except (ValueError, KeyError, TypeError, AttributeError):
                return self.send_error(400)
            self.reply("application/json", b"{}")

        def log_message(self, *args):
            pass

    return HTTPServer((host, port), Handler)


def serve(port, mode="cat", seed=None):
    session = Session(mode, seed)
    server = make_server(session, port)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    print(f"симулятор: http://127.0.0.1:{port}  (выход: Ctrl+C)")
    next_t = time.monotonic()
    try:
        while True:
            session.step()
            next_t = max(next_t + sim.DT, time.monotonic() - 1)
            time.sleep(max(0.0, next_t - time.monotonic()))
    except KeyboardInterrupt:
        pass
