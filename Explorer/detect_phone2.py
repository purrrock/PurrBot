"""Проверка YOLOv8n (Open Images V7, 601 класс) камерой телефона.

Модели yolov8n-oiv7.onnx и yolov8s-oiv7.onnx положить рядом со скриптом или в «Загрузки».
python detect_phone2.py [порог, по умолчанию 0.25] [n или s, по умолчанию s], затем открыть http://127.0.0.1:8000
"""
import json
import shutil
import subprocess
import sys
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

import cv2
import numpy as np

FILE = f"yolov8{sys.argv[2] if len(sys.argv) > 2 else 's'}-oiv7.onnx"
MODEL = Path(__file__).resolve().with_name(FILE)
if not MODEL.exists():
    MODEL = Path.home() / "storage/downloads" / FILE
SIZE, PORT = 640, 8000
MIN_SCORE = float(sys.argv[1]) if len(sys.argv) > 1 else 0.25

NAMES = (
    'Accordion|Adhesive tape|Aircraft|Airplane|Alarm clock|Alpaca|Ambulance|'
    'Animal|Ant|Antelope|Apple|Armadillo|Artichoke|Auto part|Axe|Backpack|Bagel|'
    'Baked goods|Balance beam|Ball|Balloon|Banana|Band-aid|Banjo|Barge|Barrel|'
    'Baseball bat|Baseball glove|Bat (Animal)|Bathroom accessory|'
    'Bathroom cabinet|Bathtub|Beaker|Bear|Bed|Bee|Beehive|Beer|Beetle|'
    'Bell pepper|Belt|Bench|Bicycle|Bicycle helmet|Bicycle wheel|Bidet|'
    'Billboard|Billiard table|Binoculars|Bird|Blender|Blue jay|Boat|Bomb|Book|'
    'Bookcase|Boot|Bottle|Bottle opener|Bow and arrow|Bowl|Bowling equipment|'
    'Box|Boy|Brassiere|Bread|Briefcase|Broccoli|Bronze sculpture|Brown bear|'
    'Building|Bull|Burrito|Bus|Bust|Butterfly|Cabbage|Cabinetry|Cake|Cake stand|'
    'Calculator|Camel|Camera|Can opener|Canary|Candle|Candy|Cannon|Canoe|'
    'Cantaloupe|Car|Carnivore|Carrot|Cart|Cassette deck|Castle|Cat|'
    'Cat furniture|Caterpillar|Cattle|Ceiling fan|Cello|Centipede|Chainsaw|'
    'Chair|Cheese|Cheetah|Chest of drawers|Chicken|Chime|Chisel|Chopsticks|'
    'Christmas tree|Clock|Closet|Clothing|Coat|Cocktail|Cocktail shaker|Coconut|'
    'Coffee|Coffee cup|Coffee table|Coffeemaker|Coin|Common fig|'
    'Common sunflower|Computer keyboard|Computer monitor|Computer mouse|'
    'Container|Convenience store|Cookie|Cooking spray|Corded phone|Cosmetics|'
    'Couch|Countertop|Cowboy hat|Crab|Cream|Cricket ball|Crocodile|Croissant|'
    'Crown|Crutch|Cucumber|Cupboard|Curtain|Cutting board|Dagger|Dairy Product|'
    'Deer|Desk|Dessert|Diaper|Dice|Digital clock|Dinosaur|Dishwasher|Dog|'
    'Dog bed|Doll|Dolphin|Door|Door handle|Doughnut|Dragonfly|Drawer|Dress|'
    'Drill (Tool)|Drink|Drinking straw|Drum|Duck|Dumbbell|Eagle|Earrings|'
    'Egg (Food)|Elephant|Envelope|Eraser|Face powder|Facial tissue holder|'
    'Falcon|Fashion accessory|Fast food|Fax|Fedora|Filing cabinet|Fire hydrant|'
    'Fireplace|Fish|Flag|Flashlight|Flower|Flowerpot|Flute|Flying disc|Food|'
    'Food processor|Football|Football helmet|Footwear|Fork|Fountain|Fox|'
    'French fries|French horn|Frog|Fruit|Frying pan|Furniture|Garden Asparagus|'
    'Gas stove|Giraffe|Girl|Glasses|Glove|Goat|Goggles|Goldfish|Golf ball|'
    'Golf cart|Gondola|Goose|Grape|Grapefruit|Grinder|Guacamole|Guitar|'
    'Hair dryer|Hair spray|Hamburger|Hammer|Hamster|Hand dryer|Handbag|Handgun|'
    'Harbor seal|Harmonica|Harp|Harpsichord|Hat|Headphones|Heater|Hedgehog|'
    'Helicopter|Helmet|High heels|Hiking equipment|Hippopotamus|Home appliance|'
    'Honeycomb|Horizontal bar|Horse|Hot dog|House|Houseplant|Human arm|'
    'Human beard|Human body|Human ear|Human eye|Human face|Human foot|'
    'Human hair|Human hand|Human head|Human leg|Human mouth|Human nose|'
    'Humidifier|Ice cream|Indoor rower|Infant bed|Insect|Invertebrate|Ipod|'
    'Isopod|Jacket|Jacuzzi|Jaguar (Animal)|Jeans|Jellyfish|Jet ski|Jug|Juice|'
    'Kangaroo|Kettle|Kitchen & dining room table|Kitchen appliance|'
    'Kitchen knife|Kitchen utensil|Kitchenware|Kite|Knife|Koala|Ladder|Ladle|'
    'Ladybug|Lamp|Land vehicle|Lantern|Laptop|Lavender (Plant)|Lemon|Leopard|'
    'Light bulb|Light switch|Lighthouse|Lily|Limousine|Lion|Lipstick|Lizard|'
    'Lobster|Loveseat|Luggage and bags|Lynx|Magpie|Mammal|Man|Mango|Maple|'
    'Maracas|Marine invertebrates|Marine mammal|Measuring cup|Mechanical fan|'
    'Medical equipment|Microphone|Microwave oven|Milk|Miniskirt|Mirror|Missile|'
    'Mixer|Mixing bowl|Mobile phone|Monkey|Moths and butterflies|Motorcycle|'
    'Mouse|Muffin|Mug|Mule|Mushroom|Musical instrument|Musical keyboard|'
    'Nail (Construction)|Necklace|Nightstand|Oboe|Office building|'
    'Office supplies|Orange|Organ (Musical Instrument)|Ostrich|Otter|Oven|Owl|'
    'Oyster|Paddle|Palm tree|Pancake|Panda|Paper cutter|Paper towel|Parachute|'
    'Parking meter|Parrot|Pasta|Pastry|Peach|Pear|Pen|Pencil case|'
    'Pencil sharpener|Penguin|Perfume|Person|Personal care|'
    'Personal flotation device|Piano|Picnic basket|Picture frame|Pig|Pillow|'
    'Pineapple|Pitcher (Container)|Pizza|Pizza cutter|Plant|Plastic bag|Plate|'
    'Platter|Plumbing fixture|Polar bear|Pomegranate|Popcorn|Porch|Porcupine|'
    'Poster|Potato|Power plugs and sockets|Pressure cooker|Pretzel|Printer|'
    'Pumpkin|Punching bag|Rabbit|Raccoon|Racket|Radish|Ratchet (Device)|Raven|'
    'Rays and skates|Red panda|Refrigerator|Remote control|Reptile|Rhinoceros|'
    'Rifle|Ring binder|Rocket|Roller skates|Rose|Rugby ball|Ruler|Salad|'
    'Salt and pepper shakers|Sandal|Sandwich|Saucer|Saxophone|Scale|Scarf|'
    'Scissors|Scoreboard|Scorpion|Screwdriver|Sculpture|Sea lion|Sea turtle|'
    'Seafood|Seahorse|Seat belt|Segway|Serving tray|Sewing machine|Shark|Sheep|'
    'Shelf|Shellfish|Shirt|Shorts|Shotgun|Shower|Shrimp|Sink|Skateboard|Ski|'
    'Skirt|Skull|Skunk|Skyscraper|Slow cooker|Snack|Snail|Snake|Snowboard|'
    'Snowman|Snowmobile|Snowplow|Soap dispenser|Sock|Sofa bed|Sombrero|Sparrow|'
    'Spatula|Spice rack|Spider|Spoon|Sports equipment|Sports uniform|'
    'Squash (Plant)|Squid|Squirrel|Stairs|Stapler|Starfish|Stationary bicycle|'
    'Stethoscope|Stool|Stop sign|Strawberry|Street light|Stretcher|Studio couch|'
    'Submarine|Submarine sandwich|Suit|Suitcase|Sun hat|Sunglasses|Surfboard|'
    'Sushi|Swan|Swim cap|Swimming pool|Swimwear|Sword|Syringe|Table|'
    'Table tennis racket|Tablet computer|Tableware|Taco|Tank|Tap|Tart|Taxi|Tea|'
    'Teapot|Teddy bear|Telephone|Television|Tennis ball|Tennis racket|Tent|'
    'Tiara|Tick|Tie|Tiger|Tin can|Tire|Toaster|Toilet|Toilet paper|Tomato|Tool|'
    'Toothbrush|Torch|Tortoise|Towel|Tower|Toy|Traffic light|Traffic sign|Train|'
    'Training bench|Treadmill|Tree|Tree house|Tripod|Trombone|Trousers|Truck|'
    'Trumpet|Turkey|Turtle|Umbrella|Unicycle|Van|Vase|Vegetable|Vehicle|'
    'Vehicle registration plate|Violin|Volleyball (Ball)|Waffle|Waffle iron|'
    'Wall clock|Wardrobe|Washing machine|Waste container|Watch|Watercraft|'
    'Watermelon|Weapon|Whale|Wheel|Wheelchair|Whisk|Whiteboard|Willow|Window|'
    'Window blind|Wine|Wine glass|Wine rack|Winter melon|Wok|Woman|'
    'Wood-burning stove|Woodpecker|Worm|Wrench|Zebra|Zucchini'
).split("|")

PAGE = """<!doctype html><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>YOLOv8 OIV7 тест</title>
<style>body{margin:0;background:#000;color:#fff;font:16px sans-serif}
canvas{width:100%;display:block}p{margin:8px}</style>
<p id="s">Разрешите доступ к камере</p><canvas id="c"></canvas>
<script>
const v = document.createElement('video'), c = document.getElementById('c'),
      g = c.getContext('2d'), s = document.getElementById('s');
v.muted = true; v.playsInline = true;
async function step() {
  const k = Math.min(1, 640 / Math.max(v.videoWidth, v.videoHeight));
  const shot = document.createElement('canvas');
  shot.width = v.videoWidth * k; shot.height = v.videoHeight * k;
  shot.getContext('2d').drawImage(v, 0, 0, shot.width, shot.height);
  try {
    const blob = await new Promise(r => shot.toBlob(r, 'image/jpeg', 0.8));
    const res = await (await fetch('/detect', {method: 'POST', body: blob})).json();
    c.width = shot.width; c.height = shot.height;
    g.drawImage(shot, 0, 0);
    g.lineWidth = 3; g.font = 'bold 18px sans-serif';
    for (const [x, y, w, h, score, id, name] of res.boxes) {
      const text = `${id} ${name} ${Math.round(score * 100)}%`;
      g.strokeStyle = g.fillStyle = '#0f0';
      g.strokeRect(x, y, w, h);
      const ty = Math.max(0, y - 22);
      g.fillRect(x, ty, g.measureText(text).width + 8, 22);
      g.fillStyle = '#000'; g.fillText(text, x + 4, ty + 17);
    }
    s.textContent = `Найдено: ${res.boxes.length}, распознавание ${res.ms} мс`;
  } catch (e) { s.textContent = 'Нет связи с Termux: ' + e.message; }
  setTimeout(step, 50);
}
navigator.mediaDevices.getUserMedia({video: {facingMode: 'environment'}})
  .then(async stream => { v.srcObject = stream; await v.play(); step(); })
  .catch(e => s.textContent = 'Камера недоступна: ' + e.message);
</script>"""


def detect(net, frame):
    """Все объекты: [x, y, ширина, высота, уверенность, номер, название]."""
    k = SIZE / max(frame.shape[:2])
    small = cv2.resize(frame, None, fx=k, fy=k)
    canvas = np.full((SIZE, SIZE, 3), 114, np.uint8)
    canvas[:small.shape[0], :small.shape[1]] = small
    net.setInput(cv2.dnn.blobFromImage(canvas, 1 / 255, swapRB=True))
    out = net.forward()[0].T  # 8400 строк: cx, cy, w, h и 601 оценка
    ids = out[:, 4:].argmax(1)
    scores = out[np.arange(len(ids)), 4 + ids]
    keep = scores >= MIN_SCORE
    wh = out[keep, 2:4] / k
    xy = out[keep, :2] / k - wh / 2
    boxes = np.hstack((xy, wh)).tolist()
    ids, scores = ids[keep].tolist(), scores[keep].tolist()
    found = []
    # Убираем повторные рамки отдельно для каждого класса.
    for cls in set(ids):
        same = [i for i, c in enumerate(ids) if c == cls]
        best = cv2.dnn.NMSBoxes([boxes[i] for i in same],
                                [scores[i] for i in same], MIN_SCORE, 0.45)
        for j in np.array(best).reshape(-1):
            i = same[int(j)]
            found.append([*boxes[i], scores[i], cls, NAMES[cls]])
    return found


def main():
    if not MODEL.exists():
        raise SystemExit(f"Нет файла {FILE}: скачайте его и положите рядом")
    net = cv2.dnn.readNet(str(MODEL))
    print("Модель:", MODEL.name)

    class Handler(BaseHTTPRequestHandler):
        def reply(self, kind, body):
            self.send_response(200)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            self.reply("text/html; charset=utf-8", PAGE.encode())

        def do_POST(self):
            data = self.rfile.read(int(self.headers["Content-Length"]))
            frame = cv2.imdecode(np.frombuffer(data, np.uint8), cv2.IMREAD_COLOR)
            if frame is None:
                return self.send_error(400)
            start = time.monotonic()
            boxes = detect(net, frame)
            ms = round((time.monotonic() - start) * 1000)
            self.reply("application/json",
                       json.dumps({"boxes": boxes, "ms": ms}).encode())

        def log_message(self, *args):
            pass

    server = HTTPServer(("127.0.0.1", PORT), Handler)
    address = f"http://127.0.0.1:{PORT}"
    print(f"Откройте в браузере: {address}  (Ctrl+C - выход)")
    if shutil.which("termux-open-url"):
        subprocess.run(["termux-open-url", address])
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()