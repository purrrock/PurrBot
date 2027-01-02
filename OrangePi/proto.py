"""Кадры UART по Docs/Protocol.md (та же логика, что в App/Src/proto.c)."""
import re
from dataclasses import dataclass

VERSION = 2  # PROTO_VERSION в App/Inc/proto.h
MAX_FRAME = 96  # вместе с '$' и '\n'
# Статус цели в телеметрии (App/Inc/goal.h)
(GOAL_NONE, GOAL_RUNNING, GOAL_DONE, GOAL_BLOCKED, GOAL_STALL,
 GOAL_CANCELLED, GOAL_TIMEOUT, GOAL_NO_SENSOR, GOAL_REJECTED) = range(9)
GOAL_BACK_MAX_CM = 100  # назад дальше STM32 не поедет: сзади нет датчиков
# Режимы хвоста, кадр W (App/Inc/tail.h)
TAIL_STILL, TAIL_WAG, TAIL_FLICK = 0, 1, 2


def crc8(data: bytes) -> int:
    """CRC-8/SMBUS."""
    crc = 0
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = ((crc << 1) ^ 0x07 if crc & 0x80 else crc << 1) & 0xFF
    return crc


def frame(body: str) -> bytes:
    data = body.encode("ascii")
    return b"$%s*%02X\n" % (data, crc8(data))


class Parser:
    """Байты на входе, тела кадров с верной CRC на выходе."""

    def __init__(self):
        self._buf = None  # None - ждём '$'

    def feed(self, data: bytes):
        for byte in data:
            if byte == ord("$"):
                self._buf = bytearray()
            elif self._buf is None or byte == ord("\r"):
                continue
            elif byte != ord("\n"):
                if len(self._buf) >= MAX_FRAME - 2:
                    self._buf = None
                else:
                    self._buf.append(byte)
            else:
                buf, self._buf = bytes(self._buf), None
                match = re.fullmatch(rb"(.*)\*([0-9A-F]{2})", buf, re.S)
                if match and crc8(match[1]) == int(match[2], 16):
                    yield match[1].decode("ascii", "replace")


@dataclass(frozen=True)
class Telemetry:
    bumpers: int
    fault: int
    vbat_mv: int
    enc_left: int
    enc_right: int
    source: str
    off_req: int
    pir: int | None = None  # None: прошивка без этого поля
    ir: int = 0  # биты: 1 левый, 2 центр, 4 правый
    posture: int = 0  # 0 на колёсах, 1 подняли, 2 наклон, 3 вверх ногами
    yaw: int | None = None  # сотые градуса, против часовой плюс; None: нет IMU
    held: int = 0  # пробел в терминале STM32: команды мозга не принимаются
    stall: int = 0  # заклинило колесо: ту же команду STM32 пока не выполняет
    goal_id: int | None = None  # None: прошивка без команд-целей
    goal_status: int = 0
    goal_done: int = 0  # градусы или см со знаком
    version: int | None = None  # None: прошивка без номера версии
    # ToF, мм: левый, центр, правый. None: нет датчика; 2000: впереди пусто
    tof: tuple = (None, None, None)


def version(body: str):
    """Версия протокола из кадра T или None. Поле стоит на своём месте и в
    будущих версиях, даже если остальной кадр разобрать не получится."""
    f = body.split(",")
    if len(f) > 18 and f[1] == "T" and f[18].isdigit():
        return int(f[18])
    return None


def parse_telemetry(body: str):
    f = body.split(",")
    if len(f) not in (9, 10, 11, 13, 14, 15, 18, 22) or f[1] != "T":
        return None
    try:
        imu = []
        if len(f) >= 13:
            imu = [int(f[11]), None if f[12] == "-" else int(f[12])]
        extra = {}
        if len(f) == 22:
            if int(f[18]) != VERSION:
                return None
            extra = {"version": VERSION,
                     "tof": tuple(None if v == "-" else int(v) for v in f[19:])}
        return Telemetry(*map(int, f[2:7]), f[7], int(f[8]),
                         *map(int, f[9:11]), *imu, *map(int, f[13:18]), **extra)
    except ValueError:
        return None
