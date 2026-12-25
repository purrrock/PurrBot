#!/bin/sh
# Эмулятор Blue Pill + мозг + страница в браузере (Termux и Linux).
#   sh run.sh          без камеры
#   sh run.sh cam      камера телефона через IP Webcam
#   sh run.sh АДРЕС    другая камера: номер, файл или URL
#   sh run.sh sim      симулятор комнаты (эмулятор и мозг не нужны)
# Выход: q и Enter (или Ctrl+C), эмулятор остановится сам.

cd "$(dirname "$0")" || exit 1
WEB=${WEB:-8000}
URL="http://127.0.0.1:$WEB"

if [ "$1" = sim ]; then
    WEB=${SIMWEB:-8001}
    URL="http://127.0.0.1:$WEB"
fi

pkill -f stm32_emu.py 2>/dev/null && sleep 1   # остаток прошлого запуска

EMU=
OPENER=
trap 'kill $EMU $OPENER 2>/dev/null' EXIT
trap 'exit 130' INT TERM HUP
if [ "$1" != sim ]; then
    python stm32_emu.py --no-guard </dev/null >emu.log 2>&1 &
    EMU=$!
    sleep 1
    kill -0 $EMU 2>/dev/null || { echo "эмулятор не запустился:"; cat emu.log; exit 1; }
fi

# Браузер открываем, когда страница действительно отвечает.
(
    for i in $(seq 30); do
        sleep 1
        python -c "import urllib.request as u; u.urlopen('$URL', timeout=1)" 2>/dev/null || continue
        if command -v termux-open-url >/dev/null; then
            termux-open-url "$URL"
        elif command -v xdg-open >/dev/null; then
            xdg-open "$URL"
        else
            echo "откройте $URL"
        fi
        exit
    done
    echo "страница не отвечает: $URL"
) </dev/null &
OPENER=$!

command -v termux-wake-lock >/dev/null && termux-wake-lock

case "$1" in
    "") python brain.py --web "$WEB" ;;
    sim) python sim.py --web "$WEB" ;;
    cam) PURRBOT_HFOV=${PURRBOT_HFOV:-65} \
         python brain.py --web "$WEB" --camera http://127.0.0.1:8080/video ;;
    *) python brain.py --web "$WEB" --camera "$1" ;;
esac
