cd ~/PurrBot/OrangePi
pkill -f stm32_emu.py
python stm32_emu.py --no-guard < /dev/null > emu.log 2>&1 &
sleep 1
python brain.py --web 8000 --camera

