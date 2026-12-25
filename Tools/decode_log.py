#!/usr/bin/env python3
"""Переводит кадры UART PurrBot (Docs/Protocol.md) в понятный текст.

    python Tools/decode_log.py log.txt
    python Tools/decode_log.py < log.txt

Кадр ищется в любом месте строки; то, что стоит перед ним (время, > или <),
сохраняется. Строки без кадров выводятся как есть.
"""
import re
import sys

FRAME = re.compile(r"\$([^$*\r\n]*)\*([0-9A-F]{2})")
BUMPERS = {0: "clear", 1: "left pressed", 2: "right pressed", 3: "both pressed"}
SOURCES = {"O": "Orange Pi", "R": "remote", "B": "bumper reaction", "-": "idle"}


def crc8(text):
    """CRC-8/SMBUS, как proto_crc8() в прошивке."""
    crc = 0
    for byte in text.encode():
        crc ^= byte
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07 if crc & 0x80 else crc << 1) & 0xFF
    return crc


def motor(value):
    value = int(value)
    if value == 0:
        return "stop"
    return f"{'forward' if value > 0 else 'backward'} {abs(value) / 10:g}%"


def describe(body):
    seq, kind, *f = body.split(",")
    if kind == "M" and len(f) == 2:
        text = f"Left_motor: {motor(f[0])}, Right_motor: {motor(f[1])}"
    elif kind == "S" and not f:
        text = "STOP: stop motors"
    elif kind == "H" and len(f) == 1:
        text = "Heartbeat: brain alive" if f[0] == "1" else "Heartbeat: brain shutting down"
    elif kind == "T" and len(f) == 7:
        bumpers, fault, vbat, encl, encr, source, off_req = f
        text = (f"Bumpers: {BUMPERS[int(bumpers)]}; drive: {SOURCES[source]}; "
                f"driver fault: {'YES' if fault == '1' else 'no'}; "
                f"battery: {f'{int(vbat) / 1000:.2f} V' if int(vbat) else 'not measured'}; "
                f"encoders L/R: {encl}/{encr}")
        if off_req == "1":
            text += "; SHUTDOWN REQUESTED"
    else:
        raise ValueError(kind)
    return f"#{int(seq)} {text}"


def decode(match):
    body, crc = match.groups()
    if crc8(body) != int(crc, 16):
        return f"CRC ERROR (expected {crc8(body):02X}): {match.group()}"
    try:
        return describe(body)
    except (ValueError, KeyError):
        return f"UNKNOWN FRAME: {match.group()}"


def main():
    sys.stdin.reconfigure(errors="replace")
    sys.stdout.reconfigure(encoding="utf-8")
    source = open(sys.argv[1], errors="replace") if len(sys.argv) > 1 else sys.stdin
    with source:
        for line in source:
            print(FRAME.sub(decode, line.rstrip("\r\n")), flush=True)


if __name__ == "__main__":
    main()
