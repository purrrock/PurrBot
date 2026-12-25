"""Скачать модель YOLOX-Tiny (около 20 МБ) из релиза Megvii-BaseDetection/YOLOX."""
import urllib.request
from pathlib import Path

URL = ("https://github.com/Megvii-BaseDetection/YOLOX/releases/download/"
       "0.1.1rc0/yolox_tiny.onnx")
target = Path(__file__).with_name("yolox_tiny.onnx")
urllib.request.urlretrieve(URL, target.with_suffix(".part"))
target.with_suffix(".part").replace(target)
print("готово:", target)
