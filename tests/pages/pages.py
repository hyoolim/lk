"""Visits a program with pages the way browsers and others do, and replays what was recorded.

Usage: pages.py path/to/madi path/to/stdlib
"""

import atexit
import concurrent.futures
import http.client
import http.server
import json
import os
import pathlib
import re
import shutil
import signal
import socket
import sqlite3
import subprocess
import sys
import tempfile
import threading
import time
import urllib.parse

here = pathlib.Path(__file__).parent
madi = [os.path.abspath(sys.argv[1]), "-l", os.path.abspath(sys.argv[2])]
folder = pathlib.Path(tempfile.mkdtemp())
os.environ.update({name: "" for name in os.environ if name.lower().endswith("_proxy")})


class Rates(http.server.BaseHTTPRequestHandler):
    """Answers after as many milliseconds as the address says"""

    asked = []

    def do_GET(self):
        self.asked.append(self.path)
        time.sleep(int(self.path[1:]) / 1000)
        self.send_response(200)
        self.end_headers()
        self.wfile.write(f"rate{self.path}".encode())

    def log_message(self, *args):
        pass


def fail(message):
    shutil.rmtree(folder)
    sys.exit(f"FAILED: {message}")


def show_errors(kind, error, trace):
    sys.__excepthook__(kind, error, trace)
    print((folder / "errors").read_text()[-3000:], file=sys.stderr)


sys.excepthook = show_errors


def same(what, got, wanted):
    if got != wanted:
        fail(f"{what}: got {got!r} instead of {wanted!r}")


class Shop:
    def __init__(self, *command, program="shop.madi"):
        self.errors = (folder / "errors").open("w+")
        self.output = (folder / "output").open("w+")
        self.process = subprocess.Popen(
            [*madi, *command, "--port", "0", program],
            cwd=folder,
            stdin=subprocess.PIPE,
            stdout=self.output,
            stderr=self.errors,
        )
        atexit.register(self.process.terminate)
        self.port = int(self.wait_for(r"Open http://localhost:(\d+)"))
        self.cookie = None

    def said(self):
        return (folder / "errors").read_text()

    def wait_for(self, pattern):
        for _ in range(300):
            found = re.search(pattern, self.said())

            if found:
                return found.group(1) if found.groups() else found.group()

            if self.process.poll() is not None:
                break

            time.sleep(0.1)

        fail(f"never said {pattern}: {self.said()}")

    def ask(self, method, path, body=None, headers=None, keep=None):
        """Gives the status, the headers and the body. Stays the same visitor, like a browser"""
        connection = keep or http.client.HTTPConnection("127.0.0.1", self.port, timeout=60)
        headers = {**({"Cookie": self.cookie} if self.cookie else {}), **(headers or {})}
        connection.request(method, path, body, headers)
        reply = connection.getresponse()
        data = reply.read()

        if reply.getheader("Set-Cookie"):
            self.cookie = reply.getheader("Set-Cookie").split(";")[0]

        if not keep:
            connection.close()

        return reply.status, reply.headers, data

    def text(self, method, path, body=None, headers=None):
        status, _, data = self.ask(method, path, body.encode() if isinstance(body, str) else body, headers)
        return status, data.decode()

    def form(self, path, text):
        return self.text("POST", path, text, {"Content-Type": "application/x-www-form-urlencoded"})

    def raw(self, data, pieces=1):
        """Sends bytes as they are, in so many pieces, and gives all that comes back"""
        with socket.create_connection(("127.0.0.1", self.port), timeout=60) as s:
            size = -(-len(data) // pieces)

            for i in range(0, len(data), size):
                s.sendall(data[i : i + size])

                if pieces > 1:
                    time.sleep(0.01)

            result = b""

            while part := s.recv(65536):
                result += part

            return result

    def stop(self, how=signal.SIGTERM):
        self.process.send_signal(how)
        self.process.stdin.close()
        same("exit status", self.process.wait(60), 0)
        self.errors.close()
        self.output.close()


def replay(*args):
    result = subprocess.run([*madi, "replay", *args], cwd=folder, capture_output=True, text=True, stdin=subprocess.DEVNULL)

    if result.returncode != 0:
        fail(f"replay {args}: {result.stderr}")

    return result.stdout, result.stderr


def recording():
    return max(folder.glob("*.gibo"), key=lambda p: p.stat().st_mtime_ns)


def test_replies(shop):
    status, headers, body = shop.ask("GET", "/")
    same("page", (status, body), (200, b'<!DOCTYPE html><html lang="en"><head><title>Tea</title></head><body><p>Left: 20</p></body></html>'))
    same("type of a page", headers["Content-Type"], "text/html; charset=utf-8")
    same("no guessing", headers["X-Content-Type-Options"], "nosniff")
    same("part of a path", shop.text("GET", "/teas/a%20b%2Fc%C3%A9?size=2+cups"), (200, "a b/cé 2 cups"))
    same("without braces first", shop.text("GET", "/teas/green"), (200, "the green one"))
    same("HEAD", shop.text("HEAD", "/teas/green"), (200, ""))
    same("no page", shop.text("GET", "/nothing"), (404, "Not found"))
    same("part of a page", shop.text("GET", "/teas"), (404, "Not found"))
    same("% without digits", shop.text("GET", "/teas/%zz"), (404, "Not found"))
    same("Nil for a PUT", shop.text("PUT", "/teas/a"), (204, ""))
    status, headers, _ = shop.ask("DELETE", "/teas/a")
    same("other method", (status, headers["Allow"]), (405, "GET, PUT"))
    same("page of a module", shop.text("GET", "/about")[1].count('<p class="s1">1</p>'), 1)
    same("error in a module", shop.text("GET", "/about/error")[0], 500)
    shop.wait_for(r"Nil has no baz \(line 9 of about.madi\)")
    same("undone in a module", shop.text("GET", "/about")[1].count('<p class="s1">2</p>'), 1)
    same("header", shop.text("GET", "/header", headers={"X-Color": "red"}), (200, "red"))


def test_forms(shop):
    same("form", shop.form("/orders", "tea=Caf%C3%A9+%26+x%0D%0Ay&count=3&gift=on&extras=a&extras=b")[0], 303)
    same("form without some", shop.form("/orders", "tea=b")[0], 303)
    same("too many", shop.form("/orders", "tea=b&count=10"), (422, "count: '10' is not an Integer from 1 to 9"))
    same("nothing sent", shop.form("/orders", "")[0], 422)
    as_json = {"Content-Type": "application/json"}
    same("JSON", shop.text("POST", "/orders", '{"tea": "c", "gift": true, "extras": ["q"]}', as_json)[0], 303)
    same("wrong JSON", shop.text("POST", "/orders", '{"tea": 5, "gift": true}', as_json)[0], 422)
    same("broken JSON", shop.text("POST", "/orders", '{"tea": ', as_json)[0], 400)
    same("a list", shop.text("POST", "/orders", "[1]", as_json)[0], 422)
    orders = json.loads(shop.text("GET", "/orders")[1])
    same("orders", [o["tea"] for o in orders], ["Café & x\ny", "b", "c"])
    same("first order", (orders[0]["count"], orders[0]["gift"], orders[0]["extras"]), (3, True, ["a", "b"]))
    same("password", shop.form("/hidden", "name=x&password=hunter2"), (200, "{left out} x"))
    same("not UTF-8", shop.text("POST", "/echo", b"\xff\xfe")[0], 415)
    same("text", shop.text("POST", "/echo", "한글\r\n x"), (200, "한글\r\n x"))
    picture = bytes(range(256)) * 300
    parts = b"".join(
        b'--X\r\nContent-Disposition: form-data; name="%s"%s\r\n\r\n%s\r\n' % part
        for part in [(b"title", b"", "é;".encode()), (b"picture", b'; filename="a;b.png"\r\nContent-Type: image/png', picture)]
    )
    sent = shop.text("POST", "/photo", parts + b"--X--\r\n", {"Content-Type": 'multipart/form-data; boundary="X"'})
    same("photo", sent, (200, "got é; a;b.png"))
    status, headers, body = shop.ask("GET", "/photo")
    same("photo comes back", (status, headers["Content-Type"], body == picture), (200, "image/png", True))
    same("half a photo", shop.text("POST", "/photo", parts, {"Content-Type": "multipart/form-data; boundary=X"})[0], 400)
    same("no boundary", shop.text("POST", "/photo", parts, {"Content-Type": "multipart/form-data"})[0], 400)
    nameless = b"--X\r\nContent-Disposition: form-data\r\n\r\na\r\n--X--\r\n"
    same("a part without a name", shop.text("POST", "/photo", nameless, {"Content-Type": "multipart/form-data; boundary=X"})[0], 400)


def test_visitors(shop):
    first = shop.text("GET", "/me")[1]
    token = shop.cookie
    same("same visitor", shop.text("GET", "/me")[1], first)
    shop.cookie = None
    other = shop.text("GET", "/me")[1]
    same("another one", first != other and len(other) == 16, True)
    shop.cookie = "a=b; " + token
    same("back again", shop.text("GET", "/me")[1], first)
    shop.cookie = "visitor=short"
    same("made up", shop.text("GET", "/me")[1] != first, True)
    elsewhere = [{"Origin": "https://bad.example"}, {"Sec-Fetch-Site": "cross-site"}, {"Origin": "null"}]

    for headers in elsewhere:
        same("from another site", shop.text("POST", "/orders", "tea=x", headers)[0], 403)

    here = {"Origin": f"http://127.0.0.1:{shop.port}"}
    same("from here", shop.text("POST", "/echo", "x", here), (200, "x"))
    return token


def test_undone(shop):
    left = shop.text("GET", "/")[1]
    same("error", shop.text("GET", "/error"), (500, "Something went wrong here"))
    same("not a reply", shop.text("GET", "/wrong")[0], 500)
    same("nothing happened", shop.text("GET", "/")[1], left)

    for _ in range(3):
        shop.form("/orders", "tea=many&count=5")

    same("too much", shop.form("/orders", "tea=many&count=5"), (409, "This is not possible: sold more than there is"))
    same("still there", shop.text("GET", "/")[0], 200)
    shop.wait_for("Refused .*: Error: Nil has no foo")


def test_waiting(shop):
    """Everyone asks at the same time, and none of them holds up another"""
    with concurrent.futures.ThreadPoolExecutor(20) as pool:
        start = time.time()
        slow = [pool.submit(shop.text, "GET", "/slow") for _ in range(8)]
        rates = [pool.submit(shop.text, "GET", f"/rates?wait={n}") for n in [400, 100, 200]]
        time.sleep(0.1)
        same("in the meantime", shop.text("GET", "/teas/green"), (200, "the green one"))
        same("quick", time.time() - start < 0.9 or "asan" in sys.argv[1], True)
        same("slow ones", [f.result() for f in slow], [(200, "late")] * 8)
        same("rates", [json.loads(f.result()[1])[1] for f in rates], ["rate/400", "rate/100", "rate/200"])

    same("error after waiting", shop.text("GET", "/late-error"), (500, "Something went wrong here"))
    shop.wait_for("Error: Nil has no bar")

    # Nobody waits for the first one anymore
    with socket.create_connection(("127.0.0.1", shop.port)) as s:
        s.sendall(b"GET /slow HTTP/1.1\r\nHost: a\r\n\r\n")

    same("after someone left", shop.text("GET", "/slow"), (200, "late"))


def test_files(shop):
    status, headers, body = shop.ask("GET", "/style.css")
    same("file", (status, headers["Content-Type"], body), (200, "text/css; charset=utf-8", b"body{color:red}\n"))
    same("still the same", shop.text("GET", "/style.css", headers={"If-None-Match": headers["ETag"]}), (304, ""))
    status, headers, body = shop.ask("GET", "/style.css", headers={"Range": "bytes=5-9"})
    same("part of a file", (status, headers["Content-Range"], body), (206, "bytes 5-9/16", b"color"))
    same("its end", shop.text("GET", "/style.css", headers={"Range": "bytes=-3"}), (206, "d}\n"))
    same("more than all of it", shop.text("GET", "/style.css", headers={"Range": "bytes=-99"})[0], 206)
    whole = shop.text("GET", "/style.css")[1]

    # What can't be read means all of it, as the standard for HTTP says
    for odd in ["lines=1-2", "bytes=a-b", "bytes=-", "bytes=1-2,4-5", "bytes=99-", "bytes=5-2"]:
        same(odd, shop.text("GET", "/style.css", headers={"Range": odd}), (200, whole))
    same("HEAD of a file", shop.text("HEAD", "/style.css"), (200, ""))
    same("folder", shop.ask("GET", "/more")[1]["Location"], "/more/")
    same("index", shop.text("GET", "/more/"), (200, "<p>More</p>\n"))
    big = shop.ask("GET", "/big")
    same("big file", (len(big[2]), big[2][-3:]), (5000003, b"end"))

    for path in ["/.hidden", "/more/../../shop.madi", "/%2e%2e/shop.madi", "/..%2fshop.madi", "/more", "/nope.css", "/big%00"]:
        if path != "/more":
            same(path, shop.text("GET", path)[0], 404)


def test_connections(shop):
    keep = http.client.HTTPConnection("127.0.0.1", shop.port)

    for i in range(5):
        same("kept open", shop.ask("GET", f"/teas/{i}", keep=keep)[2], f"{i} any".encode())

    keep.close()
    one = b"GET /teas/%d HTTP/1.1\r\nHost: a\r\n\r\n"
    last = b"POST /echo HTTP/1.1\r\nHost: a\r\nConnection: close\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n2;x\r\nde\r\n0\r\n\r\n"

    for pieces in [1, 40]:
        got = shop.raw(one % 1 + one % 2 + last, pieces)
        same("one after another", [part.split(b"HTTP/1.1")[0] for part in got.split(b"\r\n\r\n")[1:]], [b"1 any", b"2 any", b"abcde"])

    same("bad request", shop.raw(b"GET / HTTP/1.1\r\n\r\n").split(b"\r\n")[0], b"HTTP/1.1 400 Bad Request")
    same("too big", shop.raw(b"POST /echo HTTP/1.1\r\nHost: a\r\nContent-Length: 99999999\r\n\r\n").split(b" ")[1], b"413")
    same("whole address", shop.raw(b"GET * HTTP/1.1\r\nHost: a\r\nConnection: close\r\n\r\n").split(b" ")[1], b"400")

    with concurrent.futures.ThreadPoolExecutor(50) as pool:
        got = list(pool.map(lambda i: shop.text("GET", f"/teas/{i}"), range(300)))

    same("many at once", got, [(200, f"{i} any") for i in range(300)])


def test_recording(shop):
    for test in [test_replies, test_forms]:
        test(shop)

    token = test_visitors(shop)

    for test in [test_undone, test_waiting, test_files, test_connections]:
        test(shop)

    shop.stop()
    text = recording().read_text()

    for secret in [token.split("=")[1], "hunter2", "Cookie", "127.0.0.1:" + str(shop.port)]:
        same(f"{secret} in the recording", secret in text, False)

    asked = len(Rates.asked)
    _, said = replay(recording().name)
    same("replay", "the same as recorded" in said, True)
    _, said = replay(recording().name, "shop.madi")
    same("nothing sent in a replay", len(Rates.asked), asked)
    same("changed code", replay_changed("20", "8").count("Broken rule: sold more than there is") > 0, True)


def replay_changed(old, new):
    program = folder / "changed.madi"
    program.write_text((folder / "shop.madi").read_text().replace(f"stock := {old}", f"stock := {new}"))
    return replay(recording().name, "changed.madi")[1]


def test_long(site):
    """What madi run forgets isn't needed: rules, errors and other code still work after many requests"""
    shop = Shop("run", "--web", site)
    left = 20

    for i in range(120):
        same("page", shop.text("GET", "/")[1].count(f"Left: {left}<"), 1)

        if i % 10 == 0:
            same("error", shop.text("GET", "/error")[0], 500)

        if i % 30 == 5:
            same("order", shop.form("/orders", "tea=a&count=9")[0], 303 if left >= 9 else 409)
            left -= 9 if left >= 9 else 0

        if i % 25 == 3:
            same("rate", json.loads(shop.text("GET", "/rates?wait=1")[1])[1], "rate/1")

    program = folder / "shop.madi"
    text = program.read_text()
    program.write_text(text.replace("stock < 0", "stock < 5"))
    same("code that breaks a rule", shop.text("GET", "/teas/green")[1], "the green one")
    shop.wait_for("it breaks a rule: sold more than there is")
    program.write_text(text.replace("the green one", "the new one"))
    same("changed code", shop.text("GET", "/teas/green")[1], "the new one")
    same("orders are still there", len(json.loads(shop.text("GET", "/orders")[1])), 2)
    program.write_text(text)
    shop.stop(signal.SIGINT)


def test_kept():
    """What's in a database is still there after the server was stopped, however that happened"""
    database = folder / "kept.db"
    orders = 0

    for command in ["run", "record", "run"]:
        shop = Shop(command, "--database", "kept.db", program="kept.madi")

        for i in range(40 if command == "run" else 8):
            if i % 4 == 0 and orders < 6:
                same("order", shop.form("/orders", "tea=green&count=3&gift=on")[0], 303)
                orders += 1

            if i % 7 == 1:
                same("too many", shop.form("/orders", "tea=chai&count=4"), (409, "This is not possible: sold more than there is"))
                same("error", shop.text("GET", "/error")[0], 500)

            same("orders", len(json.loads(shop.text("GET", "/orders")[1])), orders)
            same("stock", json.loads(shop.text("GET", "/stock")[1])[1], 20 - 3 * orders)
            same("visits", shop.text("GET", "/visits")[1], str(i + 1))

        if command == "record":
            shop.stop()
            same("replay", "the same as recorded" in replay(recording().name)[1], True)
        else:
            shop.process.terminate()
            shop.process.wait()

    shop = Shop("run", "--database", "kept.db", program="kept.madi")
    before = json.loads(shop.text("GET", "/stock")[1])
    same("error after waiting", shop.text("GET", "/slow")[0], 500)
    same("before it waited", json.loads(shop.text("GET", "/stock")[1]), [n + 1 for n in before])
    first = json.loads(shop.text("GET", "/orders")[1])[0]
    same("first order", first, {"id": 1, "tea": "green", "count": 3, "gift": True})

    with sqlite3.connect(database) as db:
        same("in the file", db.execute("select count(*) from orders").fetchone()[0], orders)

    shop.stop()
    result = subprocess.run([*madi, "try", "--database", "kept.db", "--seed", "1", "--count", "100", "kept.madi"], cwd=folder, capture_output=True, text=True)
    same("found", "Broken rule: sold more than there is" in result.stdout, True)


def test_passwords():
    """Nobody can find a password in a recording, and a replay still does the same"""
    shutil.copy(here / "logins.madi", folder)
    typed = ["green t\u00e9a", "s3cret&more", "not the one", "short", "in a query", "strange name"]

    for more in [], ["--last", "1"]:
        shop = Shop("record", *more, program="logins.madi")
        login = lambda path, name, password: shop.form(path, urllib.parse.urlencode({"name": name, "password": password}))[0]
        same("too short", login("/sign-up", "ann", "short"), 422)
        same("no password", login("/sign-up", "ann", ""), 422)
        same("sign up", login("/sign-up", "ann", typed[0]), 303)
        same("sign up twice", login("/sign-up", "ann", typed[1]), 409)
        same("refused by a rule", login("/sign-up", "admin", typed[1]), 409)
        same("logged in", shop.text("GET", "/")[1], "Hello ann")
        shop.form("/log-out", "")
        same("logged out", shop.text("GET", "/")[1], "Hello stranger")
        same("wrong password", login("/log-in", "ann", typed[2]), 403)
        same("nobody", login("/log-in", "bob", typed[0]), 403)
        same("still a stranger", shop.text("GET", "/")[1], "Hello stranger")
        as_json = {"Content-Type": "application/json"}
        same("as JSON", shop.text("POST", "/log-in", json.dumps({"name": "ann", "password": typed[0]}), as_json)[0], 303)
        same("logged in again", shop.text("GET", "/")[1], "Hello ann")
        same("after waiting", shop.form("/later", "name=ann&password=green+t%C3%A9a"), (200, "yes"))
        same("in a query", shop.text("GET", "/hidden?password=in+a+query")[1], "{left out}")
        same("strange name", shop.form("/hidden", "pass%77ord=strange+name")[1], "{left out}")
        shop.stop()
        text = recording().read_text()

        for word in typed:
            for way in word, urllib.parse.quote(word), urllib.parse.quote_plus(word), json.dumps(word)[1:-1]:
                same(f"{way} in the recording", way in text, False)

        same("replay", "the same as recorded" in replay(recording().name)[1], True)

    # Other code can't ask anything new about them
    changed = (folder / "logins.madi").read_text().replace("at_least?(8)", "at_least?(9)")
    (folder / "changed.madi").write_text(changed)
    result = subprocess.run([*madi, "replay", recording().name, "changed.madi"], cwd=folder, capture_output=True, text=True)
    same("changed code", "A recording has no passwords" in result.stdout + result.stderr, True)


def test_try():
    (folder / "try.madi").write_text(
        """Order := type { count : Integer.from(1, 9) = 1, note : String? }
stock := 5
orders := Map.new
on(Put('/orders/{id}'), Order) { o, r | stock -= o.count; orders.set!(r.at('id'), o); redirect('/orders') }
on(Delete('/orders/{id}')) { r | stock += orders.at(r.at('id')).count; 'gone' }
on(Get('/find')) { r | r.at('q') == 'banana' ? { Nil.x } ! 'ok' }
never('sold more than there is') { stock < 0 }
"""
    )
    result = subprocess.run([*madi, "try", "--seed", "1", "--count", "40", "try.madi"], cwd=folder, capture_output=True, text=True)
    found = re.findall(r"(?:Broken rule|Error): .*", result.stdout)
    wanted = ["Broken rule: sold more than there is", "Error: Nil has no count (line 5)", "Error: Nil has no x (line 6)"]
    same("found", sorted(found), wanted)

    for path in folder.glob("try*.gibo"):
        same("replay of a try", "the same as recorded" in replay(path.name)[1], True)
        short = subprocess.run([*madi, "shorten", path.name], cwd=folder, capture_output=True, text=True)
        same("shorten", short.stdout.split("\n")[0] in wanted, True)


rates = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Rates)
threading.Thread(target=rates.serve_forever, daemon=True).start()
site = f"http://127.0.0.1:{rates.server_port}"
(folder / "shop.madi").write_text((here / "shop.madi").read_text().replace("SITE", site))
shutil.copy(here / "about.madi", folder)
shutil.copy(here / "kept.madi", folder)
shutil.copytree(here / "files", folder / "files")
(folder / "files" / "big").write_bytes(b"0123456789" * 500000 + b"end")
test_recording(Shop("record", "--web", site, "--files", "files"))
test_long(site)
test_passwords()
test_try()
test_kept()

shutil.rmtree(folder)
print("Pages: everything was as it should be")
