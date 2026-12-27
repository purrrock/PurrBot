#!/bin/sh
# Установка автозапуска на Orange Pi (Debian/Ubuntu). Повторный запуск обновляет.
#   sudo sh deploy/install.sh
# Нужны интернет и прошивка STM32 без PURRBOT_BRAIN_GUARD.
set -eu
[ "$(id -u)" = 0 ] || { echo "запустите через sudo"; exit 1; }
SRC=$(cd "$(dirname "$0")/.." && pwd)
APP=/opt/purrbot

apt-get update
apt-get install -y python3 python3-venv sudo

id purrbot >/dev/null 2>&1 ||
    useradd --system --no-create-home --shell /usr/sbin/nologin purrbot

mkdir -p "$APP"
cp "$SRC"/*.py "$SRC"/index.html "$SRC"/requirements*.txt "$APP"/
python3 -m venv "$APP/venv"
"$APP/venv/bin/pip" install -r "$APP/requirements.txt"
# Камера необязательна: без неё всё остальное работает.
if "$APP/venv/bin/pip" install -r "$APP/requirements-vision.txt"; then
    [ -f "$APP/yolox_tiny.onnx" ] || "$APP/venv/bin/python" "$APP/get_model.py" ||
        echo "ВНИМАНИЕ: модель не скачалась, режимы с камерой не заработают"
else
    echo "ВНИМАНИЕ: OpenCV не установился, режимы с камерой не заработают"
fi
chmod -R a+rX "$APP"

# Настройки пользователя не затираем.
[ -f /etc/default/purrbot ] ||
    install -m 644 "$SRC/deploy/purrbot.env" /etc/default/purrbot

# Единственное, что службе можно от root: выключить плату.
echo "purrbot ALL=(root) NOPASSWD: /usr/bin/systemctl --no-block poweroff" \
    >/etc/sudoers.d/purrbot.tmp
visudo -cf /etc/sudoers.d/purrbot.tmp
chmod 440 /etc/sudoers.d/purrbot.tmp
mv /etc/sudoers.d/purrbot.tmp /etc/sudoers.d/90-purrbot

# Аппаратный watchdog SoC: зависшая Linux перезагрузится сама.
mkdir -p /etc/systemd/system.conf.d
printf '[Manager]\nRuntimeWatchdogSec=15\n' \
    >/etc/systemd/system.conf.d/purrbot-watchdog.conf

install -m 644 "$SRC/deploy/purrbot.service" /etc/systemd/system/
systemctl daemon-reexec
systemctl enable purrbot
systemctl restart purrbot || true

echo
echo "Готово. Проверьте порт в /etc/default/purrbot и отключите на нём консоль:"
echo "  sudo systemctl mask --now serial-getty@ttyS1.service"
echo "Журнал: journalctl -u purrbot -f"
[ -e /dev/watchdog ] || echo "ВНИМАНИЕ: /dev/watchdog нет, аппаратный watchdog не работает"
