"""Связь с systemd без сторонних библиотек."""
import os
import socket
import subprocess


def notify(state: str) -> None:
    """sd_notify: "READY=1", "WATCHDOG=1". Без systemd ничего не делает."""
    path = os.environ.get("NOTIFY_SOCKET")
    if not path:
        return
    if path.startswith("@"):
        path = "\0" + path[1:]
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as s:
            s.sendto(state.encode(), path)
    except OSError:
        pass


def is_poweroff(jobs: str) -> bool:
    """Есть ли в выводе list-jobs запуск выключения (перезагрузка не в счёт)."""
    for line in jobs.splitlines():
        fields = line.split()
        if (len(fields) >= 3 and fields[1] in ("poweroff.target", "halt.target")
                and fields[2] == "start"):
            return True
    return False


def powering_off() -> bool:
    try:
        out = subprocess.run(["systemctl", "list-jobs", "--no-legend"],
                             capture_output=True, text=True, timeout=2).stdout
    except (OSError, subprocess.SubprocessError):
        return False
    return is_poweroff(out)


def poweroff() -> None:
    """Право на эту команду даёт sudoers из deploy/install.sh."""
    subprocess.run(["sudo", "-n", "/usr/bin/systemctl", "--no-block", "poweroff"],
                   check=False, timeout=5)
