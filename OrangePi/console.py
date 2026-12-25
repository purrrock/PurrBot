"""Строки с клавиатуры без блокировки главного цикла (работает и в Windows)."""
import queue
import threading


def start() -> queue.Queue:
    lines = queue.Queue()

    def read():
        while True:
            try:
                lines.put(input().strip().lower())
            except EOFError:
                return

    threading.Thread(target=read, daemon=True).start()
    return lines
