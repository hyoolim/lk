"""A server with made-up recipes, which answers like www.themealdb.com. The tests of the apps use it, so they give the
same every time, and work without that site.

Usage: recipes.py [port]. The last kind has 1000 recipes, to see whether a long list stays fast"""

import json
import struct
import sys
import time
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlsplit

SITE = "https://www.themealdb.com"
KINDS = ["Beef", "Chicken", "Dessert", "Pasta", "Seafood", "Side", "Vegetarian"]
HOW = ["Smoky", "Quick", "Winter", "Lemon", "Spicy", "Sunday", "Golden", "Garden", "Slow", "Crispy"]
WHAT = ["stew", "soup", "bake", "salad", "pie", "curry", "skewers", "bowl", "roast", "wrap"]
NEEDS = [("Onions", "2"), ("Olive oil", "2 tbsp"), ("Garlic", "3 cloves"), ("Salt", "1 pinch"), ("Tomatoes", "400 g")]


def name_of(kind, n):
    name = f"{HOW[n % 10]} {kind.lower()} {WHAT[(n // 10 + n) % 10]}"
    return name if n < 100 else f"{name} {n // 100 + 1}"


def short(kind, n):
    id = f"{KINDS.index(kind) + 1}{n:04}"
    return {"strMeal": name_of(kind, n), "strMealThumb": f"{SITE}/images/media/meals/{id}.png", "idMeal": id}


def whole(kind, n):
    meal = {**short(kind, n), "strCategory": kind, "strInstructions": "Chop everything.\r\n\r\nCook it slowly.\r\nServe it warm."}
    for i in range(20):
        what, amount = NEEDS[i] if i < 5 else ("", " ")
        meal[f"strIngredient{i + 1}"], meal[f"strMeasure{i + 1}"] = what, amount
    return meal


def everything():
    return [(k, n) for k in KINDS for n in range(1000 if k == KINDS[-1] else 12)]


def picture(id):
    """A PNG with two colors and a round plate"""
    size, hue = 96, int(id) * 47 % 360
    color = lambda shift: tuple(int(128 + 90 * (1 - abs(((hue + shift + 120 * c) / 60) % 6 - 3) / 1.5)) & 255 for c in range(3))
    back, plate = color(0), color(150)
    rows = b"".join(
        b"\0" + b"".join(bytes(plate if (x - 48) ** 2 + (y - 48) ** 2 < 1000 else back) for x in range(size)) for y in range(size)
    )
    chunk = lambda kind, data: struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    head = struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b"")


def answer(address):
    """The status, the type and the body for an address, of which only the path counts"""
    parts = urlsplit(address)
    if parts.path.startswith("/images/"):
        return 200, "image/png", picture(parts.path.split("/")[-1].split(".")[0])
    ask = {k: v[0] for k, v in parse_qs(parts.query).items()}
    page = parts.path.split("/")[-1]
    if page == "filter.php":
        meals = [short(k, n) for k, n in everything() if k == ask.get("c")]
    elif page == "lookup.php":
        meals = [whole(k, n) for k, n in everything() if short(k, n)["idMeal"] == ask.get("i")]
    elif page == "search.php":
        meals = [whole(k, n) for k, n in everything() if ask.get("s", "").lower() in name_of(k, n).lower()][:25]
    else:
        return 404, "text/plain", b"There is no such page"
    return 200, "application/json", json.dumps({"meals": meals or None}).encode()


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        status, kind, body = answer(self.path)

        # Long enough to see that something is loading
        time.sleep(0.3 if kind != "image/png" else 0)
        self.send_response(status)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Access-Control-Allow-Origin", "*")
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_):
        pass


if __name__ == "__main__":
    ThreadingHTTPServer(("127.0.0.1", int(sys.argv[1]) if len(sys.argv) > 1 else 8080), Handler).serve_forever()
